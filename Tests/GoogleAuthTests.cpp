// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Google sign-in (Google Drive) on a fake Google: PKCE S256 checked by the fake /token, a state refused when it is not
// ours, a port chosen by the system, refresh before expiry and on demand, revoke at sign-out, tokens hidden from the
// logs, accounts.json 0600 written atomically, the JSON downloaded from Google Cloud imported.
#include "TestFramework.h"
#include "MockHttpServer.h"
#include "../Source/Providers/GoogleAuth.h"
#include "../Source/Providers/StreamingProviders.h"
#include "../Source/Core/Secrets.h"
#include <juce_cryptography/juce_cryptography.h>
#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

namespace
{
    juce::StringPairArray formFields (const juce::String& body)
    {
        juce::StringPairArray f;
        for (const auto& pair : juce::StringArray::fromTokens (body, "&", {}))
            f.set (juce::URL::removeEscapeChars (pair.upToFirstOccurrenceOf ("=", false, false).replace ("+", " ")),
                   juce::URL::removeEscapeChars (pair.fromFirstOccurrenceOf ("=", false, false).replace ("+", " ")));
        return f;
    }
    juce::String param (const juce::URL& u, const juce::String& name)
    {
        const auto i = u.getParameterNames().indexOf (name);
        return i >= 0 ? u.getParameterValues()[i] : juce::String();
    }
    /** The browser: GET the redirect URI the way Google would after consent. */
    void hit (const juce::String& url)
    {
        juce::URL (url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs (3000));
    }
}

NX_TEST_SECTION (163, "Connexion Google (Drive) : PKCE S256, state, port libre, rafraîchissement, révocation, jetons masqués, accounts.json 0600 atomique, import du JSON Google")
{
    std::mutex lock;
    juce::String challenge, lastGrant, revoked;
    int tokenCalls = 0, issued = 0;
    nxtest::MockHttpServer google ([&] (const nx::RemoteServer::Request& req)
    {
        std::lock_guard<std::mutex> l (lock);
        if (req.path.endsWith ("/token"))
        {
            ++tokenCalls;
            const auto f = formFields (req.body);
            lastGrant = f["grant_type"];
            if (f["client_id"] != "cid.apps.googleusercontent.com" || f["client_secret"] != "GOCSPX-secret")
                return nxtest::FakeResponse::json (401, R"({"error":"invalid_client"})");
            if (lastGrant == "authorization_code")
            {
                if (f["code"] != "the-code" || nx::GoogleAuth::challengeFor (f["code_verifier"]) != challenge || ! f["redirect_uri"].startsWith ("http://127.0.0.1:"))
                    return nxtest::FakeResponse::json (400, R"({"error":"invalid_grant","error_description":"PKCE"})");
                ++issued;
                return nxtest::FakeResponse::json (200, R"({"access_token":"ya29.access-)" + juce::String (issued) + R"(","expires_in":3599,"refresh_token":"1//refresh-token","token_type":"Bearer"})");
            }
            if (lastGrant == "refresh_token" && f["refresh_token"] == "1//refresh-token")
            {
                ++issued;
                return nxtest::FakeResponse::json (200, R"({"access_token":"ya29.access-)" + juce::String (issued) + R"(","expires_in":3599})");
            }
            return nxtest::FakeResponse::json (400, R"({"error":"invalid_grant"})");
        }
        if (req.path.endsWith ("/revoke")) { revoked = formFields (req.body)["token"]; return nxtest::FakeResponse::json (200, "{}"); }
        if (req.path.contains ("/about"))
            return req.headers["authorization"].startsWith ("Bearer ya29.") ? nxtest::FakeResponse::json (200, R"({"user":{"emailAddress":"melomane@example.com"}})")
                                                                            : nxtest::FakeResponse::json (401, "{}");
        return nxtest::FakeResponse::json (404, "{}");
    });
    nx::GoogleEndpoints ep;
    ep.auth = google.base() + "/o/oauth2/v2/auth";
    ep.token = google.base() + "/token";
    ep.revoke = google.base() + "/revoke";
    ep.drive = google.base() + "/drive/v3";

    const auto file = t.tempDir.getChildFile ("gauth163").getChildFile ("accounts.json");
    file.getParentDirectory().deleteRecursively();
    nx::CredentialStore creds (file);
    nx::GoogleAuth auth (creds, ep);

    // the JSON from Google Cloud: a Desktop client is imported, a Web client is refused with a hint
    juce::String id, secret, err;
    const bool imported = nx::GoogleAuth::parseClientJson (R"({"installed":{"client_id":"cid.apps.googleusercontent.com","project_id":"aura","client_secret":"GOCSPX-secret","redirect_uris":["http://localhost"]}})", id, secret, err);
    juce::String id2, secret2, err2;
    const bool web = nx::GoogleAuth::parseClientJson (R"({"web":{"client_id":"x","client_secret":"y"}})", id2, secret2, err2);
    t.check (imported && id == "cid.apps.googleusercontent.com" && secret == "GOCSPX-secret" && ! web && err2.contains ("Desktop"),
             "JSON Google : client « Application de bureau » importé, client Web refusé avec la marche à suivre"_t);
    auth.setClient (id, secret);
    t.check (auth.isConfigured() && ! auth.isSignedIn() && nx::secrets::redact ("s=GOCSPX-secret").contains ("GOCSPX") == false,
             "identifiants enregistrés, secret client masqué dans les journaux"_t);

    // 1. a page that did not start this sign-in redirects first (wrong state): ignored; then Google's own redirect
    juce::String opened, sawState, sawMethod, sawScope, sawAccess;
    auth.openBrowser = [&] (const juce::URL& u)
    {
        opened = u.toString (true);
        { std::lock_guard<std::mutex> l (lock); challenge = param (u, "code_challenge"); }
        sawState = param (u, "state"); sawMethod = param (u, "code_challenge_method");
        sawScope = param (u, "scope"); sawAccess = param (u, "access_type");
        const auto redirect = param (u, "redirect_uri");
        std::thread ([redirect, state = sawState]
        {
            hit (redirect + "?code=evil-code&state=forged");
            hit (redirect + "?code=the-code&state=" + state);
        }).detach();
        return true;
    };
    juce::String signErr;
    const bool signedIn = auth.signIn (signErr, 10000);
    t.check (signedIn && auth.isSignedIn() && auth.getAccount() == "melomane@example.com", "connexion : code échangé, compte lu"_t + (signErr.isEmpty() ? juce::String() : " — " + signErr));
    t.check (sawMethod == "S256" && sawState.length() >= 32 && sawScope == nx::GoogleAuth::scope && sawAccess == "offline"
                 && opened.contains ("127.0.0.1%3A") && ! opened.contains ("127.0.0.1%3A0%2F"),
             "URL d'autorisation : PKCE S256, state aléatoire, drive.readonly seul, accès hors ligne, port choisi par le système"_t);

    // 2. tokens: hidden from logs; accounts.json private (0600), never a half-written file
    const auto access1 = auth.accessToken();
    t.check (access1 == "ya29.access-1" && nx::secrets::redact ("Bearer " + access1 + " 1//refresh-token").contains ("ya29") == false
                 && nx::secrets::redact ("1//refresh-token").contains ("refresh-token") == false,
             "jetons d'accès et de rafraîchissement masqués par secrets::redact"_t);
   #if ! JUCE_WINDOWS
    struct stat st {};
    ::stat (file.getFullPathName().toRawUTF8(), &st);
    t.check ((st.st_mode & 0777) == 0600, "accounts.json en 0600"_t);
   #endif
    t.check (! file.getSiblingFile ("accounts.json.tmp").exists() && juce::JSON::parse (file).isObject(), "accounts.json écrit de façon atomique (aucun fichier temporaire laissé, JSON valide)"_t);

    // 3. refresh: before expiry (2 minutes) and on a 401
    creds.set ("gdrive", "expires_at", juce::String (juce::Time::currentTimeMillis() + 60000));
    const auto access2 = auth.accessToken();
    const bool refreshed = access2 == "ya29.access-2" && lastGrant == "refresh_token";
    const auto calls = tokenCalls;
    auth.accessToken();
    t.check (refreshed && tokenCalls == calls, "jeton rafraîchi avant son expiration, puis réutilisé sans nouvelle requête"_t);
    t.check (auth.refreshNow() && auth.accessToken() == "ya29.access-3" && auth.authHeader() == "Authorization: Bearer ya29.access-3\r\n",
             "rafraîchissement à la demande (après un 401)"_t);

    // 4. a second store reading the same file: still signed in (restart)
    {
        nx::CredentialStore again (file);
        nx::GoogleAuth restarted (again, ep);
        t.check (restarted.isSignedIn() && restarted.getAccount() == "melomane@example.com", "session retrouvée au redémarrage"_t);
    }

    // 5. sign out: revoked at Google, tokens forgotten, client kept
    auth.signOut (true);
    t.check (revoked == "1//refresh-token" && ! auth.isSignedIn() && auth.accessToken().isEmpty() && auth.isConfigured()
                 && juce::JSON::toString (juce::JSON::parse (file)).contains ("ya29") == false,
             "déconnexion : jeton révoqué chez Google, jetons effacés, identifiants client gardés"_t);

    // 6. Google refuses (consent denied): a clear error, nothing stored
    auth.openBrowser = [&] (const juce::URL& u)
    {
        const auto redirect = param (u, "redirect_uri"), state = param (u, "state");
        std::thread ([redirect, state] { hit (redirect + "?error=access_denied&state=" + state); }).detach();
        return true;
    };
    juce::String deniedErr;
    t.check (! auth.signIn (deniedErr, 10000) && deniedErr.isNotEmpty() && ! auth.isSignedIn(), "consentement refusé : erreur claire, rien d'enregistré"_t);
}
