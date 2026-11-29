/*
 * LegacyClonk
 *
 * Copyright (c) 1998-2000, Matthes Bender (RedWolf Design)
 * Copyright (c) 2017-2023, The LegacyClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 *
 * "Clonk" is a registered trademark of Matthes Bender, used with permission.
 * See accompanying file "TRADEMARK" for details.
 *
 * To redistribute this file separately, substitute the full license texts
 * for the above references.
 */

/* Gamepad control - forwards gamepad events of opened gamepads to Game.KeyboardInput */

#pragma once

#ifdef _WIN32
#include "C4Windows.h"
#include <mmsystem.h>

#include <array>
#include <cinttypes>
#endif

#ifdef USE_SDL_FOR_GAMEPAD
#include <C4KeyboardInput.h>
#include <StdSdlSubSystem.h>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#endif

union SDL_Event;
typedef union SDL_Event SDL_Event;

#ifdef _WIN32

class C4GamePad
{
public:
	enum AxisPos { Low, Mid, High, }; // quantized axis positions
	enum AxisPOV { X = 6, Y = 7 }; // virtual axises of the coolie hat

	static constexpr int32_t MaxGamePad{15}, // maximum number of supported gamepads
	                         MaxCalAxis{6},  // maximum number of calibrated axises
	                         MaxAxis   {8};  // number of axises plus coolie hat axises

public:
	C4GamePad(int id);
	~C4GamePad();

public:
	void SetCalibration(uint32_t *pdwAxisMin, uint32_t *pdwAxisMax, bool *pfAxisCalibrated);
	void GetCalibration(uint32_t *pdwAxisMin, uint32_t *pdwAxisMax, bool *pfAxisCalibrated);

	bool Update(); // read current gamepad data
	uint32_t GetCurrentButtons(); // returns bitmask of pressed buttons for last retrieved info
	AxisPos GetAxisPos(int idAxis); // return axis extension - mid for error or center position

	void IncRef();
	bool DecRef();
	int32_t GetID() const { return id; }

public:
	std::array<uint32_t, MaxCalAxis> dwAxisMin;
	std::array<uint32_t, MaxCalAxis> dwAxisMax; // axis ranges - auto calibrated
	std::array<bool, MaxCalAxis> fAxisCalibrated; // set if an initial value for axis borders has been determined already
	std::array<AxisPos, MaxAxis> AxisPosis;

	int iRefCount;
	uint32_t Buttons;

private:
	int id; // gamepad number
	JOYINFOEX joynfo; // WIN32 gamepad info
};
#endif

class C4GamePadControl
{
#ifdef _WIN32

private:
	std::array<C4GamePad *, C4GamePad::MaxGamePad> Gamepads{};
	int iNumGamepads;

public:
	void OpenGamepad(int id);  // add gamepad ref
	void CloseGamepad(int id); // del gamepad ref
	static C4GamePadControl *pInstance; // singleton

#elif defined(USE_SDL_FOR_GAMEPAD)

public:
	void FeedEvent(const SDL_Event &event);
	const char *GetDeviceName(int slot) const;
	bool UsesStandardLayout(int slot) const;
	bool UsesPlayStationLayout(int slot) const;
	const char *GetButtonGlyph(int slot, C4KeyCode key) const;
	bool OtherBindingHeld(C4KeyCode key, int action) const;
	const char *GetButtonName(C4KeyCode key) const;
	void CaptureDevice(std::function<void(SDL_JoystickID)> callback);
	void AssignDevice(SDL_JoystickID id, int slot);
	void ReleaseSlot(int slot);

private:
	struct Device
	{
		std::unique_ptr<SDL_GameController, decltype(&SDL_GameControllerClose)> controller{nullptr, SDL_GameControllerClose};
		std::unique_ptr<SDL_Joystick, decltype(&SDL_JoystickClose)> joystick{nullptr, SDL_JoystickClose};
		std::string identity;
		std::string name;
		int slot = -1;
		// A stick and the D-pad may both hold the same logical direction.
		std::map<uint8_t, unsigned> held;
	};

	StdSdlSubSystem controllerSubsystem;
	std::map<SDL_JoystickID, Device> devices;
	std::function<void(SDL_JoystickID)> capture;
	std::optional<std::pair<SDL_JoystickID, uint8_t>> captureButton;

	void AddDevice(int index);
	void FillSlots();
	Device *FindSlot(int slot);
	void SetKey(SDL_JoystickID id, uint8_t key, bool down, unsigned source = 1);
	void Axis(SDL_JoystickID id, uint8_t axis, int value);

#endif

public:
	C4GamePadControl();
	~C4GamePadControl();
	void Clear();
	int GetGamePadCount();
	void Execute();
};

// Return the XInputButtons sprite index corresponding to a standard SDL
// game-controller binding, or -1 when the key has no standard icon.
int GamepadKeyIconIndex(C4KeyCode key);

class C4GamePadOpener
{
#ifdef _WIN32
	int iGamePad;
#endif

public:
	C4GamePadOpener(int iGamePad);
	~C4GamePadOpener();
	void SetGamePad(int iNewGamePad);
};
