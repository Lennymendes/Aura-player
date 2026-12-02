// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../../Tests/TestFramework.h"
#include <iostream>

namespace nx
{

class AppController;
class SplashScreen;

class NXPlayerApplication final : public juce::JUCEApplication
{
public:
    NXPlayerApplication();
    ~NXPlayerApplication() override;
    const juce::String getApplicationName() override    { return "Aura"; }
    const juce::String getApplicationVersion() override { return NX_VERSION; }
    bool moreThanOneInstanceAllowed() override          { return getCommandLineParameters().contains ("--selftest"); }

    void initialise (const juce::String& commandLine) override;
    void shutdown() override;
    /** Close button, Cmd+Q, Alt+F4: may ask first (Réglages › Interface › Confirmer à la fermeture). */
    void systemRequestedQuit() override;
    void anotherInstanceStarted (const juce::String& commandLine) override;

    static AppController* getController();

private:
    std::unique_ptr<AppController> controller;
    std::unique_ptr<SplashScreen> splash;
};

} // namespace nx
