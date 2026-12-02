// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// The HTTP calls of the integrations (Discord artwork, scrobbling) go through this function object, so the tests can
// answer them without any network. Blocking: integrations thread only.
#pragma once

#include "../Providers/Http.h"
#include <functional>

namespace nx
{

using HttpTransport = std::function<HttpResponse (const juce::String& method, const juce::URL& url,
                                                  const juce::StringPairArray& headers, const juce::String& body)>;

/** The real network: httpRequest with a 10 s ceiling (status 0 when unreachable). */
inline HttpTransport defaultHttpTransport()
{
    return [] (const juce::String& method, const juce::URL& url, const juce::StringPairArray& headers, const juce::String& body)
    {
        return httpRequest (method, url, headers, body, 10000);
    };
}

} // namespace nx
