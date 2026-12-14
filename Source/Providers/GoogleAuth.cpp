// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "GoogleAuth.h"
#include "Http.h"
#include "StreamingProviders.h"
#include "../Core/Secrets.h"
#include "../Core/AudioLog.h"
#include "../Core/Text.h"
#include <juce_cryptography/juce_cryptography.h>
#include <random>

namespace nx
{

namespace
{
    constexpr const char* service = "gdrive";

    juce::String base64Url (const void* data, size_t n)
    {
        return juce::Base64::toBase64 (data, n).replaceCharacter ('+', '-').replaceCharacter ('/', '_').trimCharactersAtEnd ("=");
    }

    juce::int64 nowMs() { return juce::Time::currentTimeMillis(); }
}

GoogleAuth::GoogleAuth (CredentialStore& c, GoogleEndpoints e) : creds (c), endpoints (std::move (e))
{
    for (auto* key : { "access_token", "refresh_token", "client_secret" }) secrets::registerSecret (creds.get (service, key));
}

juce::String GoogleAuth::randomToken (int length)
{
    static const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
    std::random_device rd;                     // the system's source (urandom, BCryptGenRandom...), not a seeded PRNG
    juce::String s;
    for (int i = 0; i < length; ++i) s << chars[rd() % 66];
    return s;
}

juce::String GoogleAuth::challengeFor (const juce::String& verifier)
{
    const juce::SHA256 sha (verifier.toUTF8());
    const auto raw = sha.getRawData();
    return base64Url (raw.getData(), raw.getSize());
}

bool GoogleAuth::isConfigured() const { return creds.get (service, "client_id").isNotEmpty() && creds.get (service, "client_secret").isNotEmpty(); }
bool GoogleAuth::isSignedIn() const   { return creds.get (service, "refresh_token").isNotEmpty(); }
juce::String GoogleAuth::getClientId() const { return creds.get (service, "client_id"); }
juce::String GoogleAuth::getAccount() const  { return creds.get (service, "account"); }

void GoogleAuth::setClient (const juce::String& id, const juce::String& secret)
{
    creds.set (service, "client_id", id.trim());
    if (secret.trim().isEmpty()) return;                       // only the id typed: the secret stays
    creds.set (service, "client_secret", secret.trim());
    secrets::registerSecret (secret.trim());
}

bool GoogleAuth::parseClientJson (const juce::String& json, juce::String& id, juce::String& secret, juce::String& error)
{
    const auto v = juce::JSON::parse (json);
    if (v.hasProperty ("web"))
    {
        error = "ce fichier décrit un client « Application Web » : créez un client « Application de bureau » (Desktop) et téléchargez son JSON"_t;
        return false;
    }
    const auto installed = v.getProperty ("installed", {});
    id = installed.getProperty ("client_id", {}).toString().trim();
    secret = installed.getProperty ("client_secret", {}).toString().trim();
    if (id.isEmpty() || secret.isEmpty())
    {
        error = "fichier JSON Google non reconnu (section « installed » avec client_id et client_secret attendue)"_t;
        return false;
    }
    return true;
}

bool GoogleAuth::storeTokens (const juce::var& j)
{
    const auto access = j.getProperty ("access_token", {}).toString();
    if (access.isEmpty()) return false;
    secrets::registerSecret (access);
    creds.set (service, "access_token", access);
    const auto expires = (int) j.getProperty ("expires_in", 3600);
    creds.set (service, "expires_at", juce::String (nowMs() + (juce::int64) expires * 1000));
    if (const auto refresh = j.getProperty ("refresh_token", {}).toString(); refresh.isNotEmpty())
    {
        secrets::registerSecret (refresh);
        creds.set (service, "refresh_token", refresh);
    }
    return true;
}

bool GoogleAuth::signIn (juce::String& error, int timeoutMs)
{
    if (! isConfigured()) { error = "identifiants Google manquants : importez le fichier JSON de votre client (Application de bureau)"_t; return false; }
    OAuthLoopback loopback;                    // listening before the browser opens
    if (! loopback.open (0, error)) return false;
    const auto redirect = "http://127.0.0.1:" + juce::String (loopback.getPort()) + "/callback";
    const auto verifier = randomToken (64), state = randomToken (32);
    const auto url = juce::URL (endpoints.auth)
                         .withParameter ("client_id", getClientId())
                         .withParameter ("redirect_uri", redirect)
                         .withParameter ("response_type", "code")
                         .withParameter ("scope", scope)
                         .withParameter ("code_challenge", challengeFor (verifier))
                         .withParameter ("code_challenge_method", "S256")
                         .withParameter ("state", state)
                         .withParameter ("access_type", "offline")      // a refresh token
                         .withParameter ("prompt", "consent");          // ... every time (a second sign-in too)
    if (! openBrowser (url)) { error = "impossible d'ouvrir le navigateur"_t; return false; }
    const auto code = loopback.waitForCode (timeoutMs, error, state);
    if (code.isEmpty()) return false;

    juce::StringPairArray f;
    f.set ("code", code);
    f.set ("client_id", getClientId());
    f.set ("client_secret", creds.get (service, "client_secret"));
    f.set ("redirect_uri", redirect);
    f.set ("grant_type", "authorization_code");
    f.set ("code_verifier", verifier);
    juce::StringPairArray h;
    h.set ("Content-Type", "application/x-www-form-urlencoded");
    const auto r = httpRequest ("POST", juce::URL (endpoints.token), h, formEncode (f));
    const auto j = r.json();
    if (! storeTokens (j) || creds.get (service, "refresh_token").isEmpty())
    {
        const auto desc = j.getProperty ("error_description", j.getProperty ("error", {})).toString();
        error = "Google a refusé la connexion : "_t + (desc.isNotEmpty() ? desc : "HTTP " + juce::String (r.status));
        return false;
    }
    // the account, shown in Réglages (Drive's "about": no extra scope needed)
    juce::StringPairArray auth;
    auth.set ("Authorization", "Bearer " + creds.get (service, "access_token"));
    const auto about = httpRequest ("GET", juce::URL (endpoints.drive + "/about?fields=user(emailAddress,displayName)"), auth).json();
    creds.set (service, "account", about.getProperty ("user", {}).getProperty ("emailAddress", {}).toString());
    return true;
}

bool GoogleAuth::refreshNow()
{
    // one refresh at a time, without holding a lock over the network: the others wait for its result (20 s at most)
    if (refreshing.exchange (true))
    {
        const auto before = creds.get (service, "access_token");
        for (int i = 0; i < 400 && refreshing.load(); ++i) juce::Thread::sleep (50);
        return creds.get (service, "access_token") != before;
    }
    struct Done { std::atomic<bool>& f; ~Done() { f = false; } } done { refreshing };
    driveLog (juce::String::fromUTF8 ("renouvellement du jeton d'accès"));
    const auto refresh = creds.get (service, "refresh_token");
    if (refresh.isEmpty()) return false;
    juce::StringPairArray f;
    f.set ("client_id", getClientId());
    f.set ("client_secret", creds.get (service, "client_secret"));
    f.set ("refresh_token", refresh);
    f.set ("grant_type", "refresh_token");
    juce::StringPairArray h;
    h.set ("Content-Type", "application/x-www-form-urlencoded");
    const auto r = httpRequest ("POST", juce::URL (endpoints.token), h, formEncode (f));
    const bool ok = storeTokens (r.json());
    driveLog (ok ? juce::String::fromUTF8 ("   jeton renouvelé") : "   refus (HTTP " + juce::String (r.status) + ")");
    return ok;
}

juce::String GoogleAuth::accessToken()
{
    if (! isSignedIn()) return {};
    const auto expiresAt = creds.get (service, "expires_at").getLargeIntValue();
    if (creds.get (service, "access_token").isEmpty() || expiresAt - nowMs() < 120000) refreshNow();
    return creds.get (service, "access_token");
}

juce::String GoogleAuth::authHeader()
{
    const auto token = accessToken();
    return token.isEmpty() ? juce::String() : "Authorization: Bearer " + token + "\r\n";
}

void GoogleAuth::signOut (bool revoke)
{
    const auto token = creds.get (service, "refresh_token").isNotEmpty() ? creds.get (service, "refresh_token") : creds.get (service, "access_token");
    if (revoke && token.isNotEmpty())
    {
        juce::StringPairArray h;
        h.set ("Content-Type", "application/x-www-form-urlencoded");
        juce::StringPairArray f;
        f.set ("token", token);
        httpRequest ("POST", juce::URL (endpoints.revoke), h, formEncode (f), 8000);   // offline: forgotten here anyway
    }
    for (auto* key : { "access_token", "refresh_token", "expires_at", "account" }) creds.set (service, key, {});
}

} // namespace nx
