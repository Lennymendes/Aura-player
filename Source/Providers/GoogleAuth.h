// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Google sign-in for Google Drive (OAuth 2.0 for desktop apps): the user's own Google Cloud project ("Desktop" client,
// consent screen published "In production"), scope drive.readonly. Browser of the system, loopback redirect on
// 127.0.0.1 with a port chosen by the system, PKCE S256 and a state; tokens in accounts.json (0600, written atomically),
// every one of them registered with secrets::redact; the access token refreshed before it expires and on a 401;
// sign-out revokes it at Google.
#pragma once

#include "MediaProvider.h"
#include <functional>
#include <atomic>

namespace nx
{

struct GoogleEndpoints
{
    juce::String auth = "https://accounts.google.com/o/oauth2/v2/auth";
    juce::String token = "https://oauth2.googleapis.com/token";
    juce::String revoke = "https://oauth2.googleapis.com/revoke";
    juce::String drive = "https://www.googleapis.com/drive/v3";
};

class GoogleAuth
{
public:
    static constexpr const char* scope = "https://www.googleapis.com/auth/drive.readonly";

    GoogleAuth (CredentialStore& credentials, GoogleEndpoints endpoints = {});

    /** A client id and secret: typed in, imported from Google's JSON, or compiled in (NX_GDRIVE_CLIENT_ID / _SECRET). */
    bool isConfigured() const;
    bool isSignedIn() const;
    /** An empty secret keeps the one stored (the id typed alone). */
    void setClient (const juce::String& clientId, const juce::String& clientSecret);
    juce::String getClientId() const;
    /** client_secret_*.json downloaded from Google Cloud: its "installed" section (a Desktop client). False with a
        message for anything else (a "web" client cannot use a loopback redirect with any port). */
    static bool parseClientJson (const juce::String& json, juce::String& clientId, juce::String& clientSecret, juce::String& error);

    /** Opens the browser and waits (up to timeoutMs) for the redirect. Blocking: call it off the message thread. */
    bool signIn (juce::String& error, int timeoutMs = 300000);
    /** The browser opener (tests: a fake browser that follows the URL). */
    std::function<bool (const juce::URL&)> openBrowser = [] (const juce::URL& u) { return u.launchInDefaultBrowser(); };

    /** A valid access token (refreshed first when it ends within 2 minutes); empty if not signed in / refused. */
    juce::String accessToken();
    /** "Authorization: Bearer <token>\r\n" */
    juce::String authHeader();
    /** A 401: refresh now (true = try again). */
    bool refreshNow();
    /** The account's e-mail address (shown in Réglages), read at sign-in. */
    juce::String getAccount() const;
    /** Revokes the token at Google (when asked) and forgets every token; the client id / secret stay. */
    void signOut (bool revoke = true);

    const GoogleEndpoints& getEndpoints() const noexcept { return endpoints; }
    /** A PKCE verifier / state from the system's random source. */
    static juce::String randomToken (int length);
    static juce::String challengeFor (const juce::String& verifier);

private:
    bool storeTokens (const juce::var& json);

    CredentialStore& creds;
    GoogleEndpoints endpoints;
    std::atomic<bool> refreshing { false };
};

} // namespace nx
