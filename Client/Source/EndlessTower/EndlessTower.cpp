// Copyright Epic Games, Inc. All Rights Reserved.

#include "Windows/WindowsPlatformApplicationMisc.h"

#include "Launch/Launch.h"

// Launch the game
//
int WINAPI WinMain(HINSTANCE hInInstance, HINSTANCE hPrevInstance, PSTR lpCmdLine, int nCmdShow)
{
	// Execute the game
	return LaunchWindowsStartup(hInInstance, hPrevInstance, lpCmdLine, nCmdShow, &FEngineLoop::PreInit, &FEngineLoop::Init, &FEngineLoop::Tick, &FEngineLoop::Exit);
}