/*
 * LegacyClonk
 *
 * Copyright (c) 1998-2000, Matthes Bender (RedWolf Design)
 * Copyright (c) 2017-2024, The LegacyClonk Team and contributors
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

/* Gamepad control */

#include <C4GamePadCon.h>

#include <C4ObjectCom.h>
#include <C4Log.h>
#include <C4Game.h>
#include <C4KeyboardInput.h>

int GamepadKeyIconIndex(C4KeyCode key)
{
	if (!Key_IsGamepad(key)) return -1;
	if (Key_IsGamepadButton(key))
	{
		// The icon sheet follows the XInput layout while SDL uses its
		// standardized SDL_CONTROLLER_BUTTON_* ordering.
		static constexpr int buttonIcons[] = {12, 13, 14, 15, 5, 10, 4, 6, 7, 8, 9};
		const unsigned button = Key_GetGamepadButtonIndex(key);
		return button < std::size(buttonIcons) ? buttonIcons[button] : -1;
	}
	if (Key_IsGamepadAxis(key))
	{
		const unsigned axis = Key_GetGamepadAxisIndex(key);
		if (axis >= 6) return -1;
		const bool high = Key_IsGamepadAxisHigh(key);
		// The sheet uses the legacy XInput direction ordering for sticks,
		// and places the active trigger icons in the high slots.
		if (axis >= 4) return 16 + axis * 2 + (high ? 1 : 0);
		return 16 + axis * 2 + (high ? 0 : 1);
	}
	return -1;
}

#ifdef _WIN32
#include "C4Windows.h"
#include <numbers>
#include <windowsx.h>

static uint32_t POV2Position(DWORD dwPOV, bool fVertical)
{
	// POV value is a 360° angle multiplied by 100
	double dAxis;
	// Centered
	if (dwPOV == JOY_POVCENTERED)
		dAxis = 0.0;
	// Angle: convert to linear value -100 to +100
	else
	{
		const auto angleRad = dwPOV * std::numbers::pi / (180.0 * 100);
		dAxis = (fVertical ? -cos(angleRad) : sin(angleRad)) * 100.0;
	}
	// Gamepad configuration wants unsigned and gets 0 to 200
	return static_cast<uint32_t>(dAxis + 100.0);
}

C4GamePad::C4GamePad(int id) : iRefCount{1}, Buttons{0}, id{id}
{
	std::fill(AxisPosis.begin(), AxisPosis.end(), Mid);
	SetCalibration(&(Config.Gamepads[id].AxisMin[0]), &(Config.Gamepads[id].AxisMax[0]), &(Config.Gamepads[id].AxisCalibrated[0]));
}

C4GamePad::~C4GamePad()
{
	GetCalibration(&(Config.Gamepads[id].AxisMin[0]), &(Config.Gamepads[id].AxisMax[0]), &(Config.Gamepads[id].AxisCalibrated[0]));
}

void C4GamePad::SetCalibration(uint32_t *pdwAxisMin, uint32_t *pdwAxisMax, bool *pfAxisCalibrated)
{
	// params to calibration
	for (int i = 0; i < MaxCalAxis; ++i)
	{
		dwAxisMin[i] = pdwAxisMin[i];
		dwAxisMax[i] = pdwAxisMax[i];
		fAxisCalibrated[i] = pfAxisCalibrated[i];
	}
}

void C4GamePad::GetCalibration(uint32_t *pdwAxisMin, uint32_t *pdwAxisMax, bool *pfAxisCalibrated)
{
	// calibration to params
	for (int i = 0; i < MaxCalAxis; ++i)
	{
		pdwAxisMin[i] = dwAxisMin[i];
		pdwAxisMax[i] = dwAxisMax[i];
		pfAxisCalibrated[i] = fAxisCalibrated[i];
	}
}

bool C4GamePad::Update()
{
	joynfo.dwSize = sizeof(joynfo);
	joynfo.dwFlags = JOY_RETURNBUTTONS | JOY_RETURNRAWDATA | JOY_RETURNX | JOY_RETURNY | JOY_RETURNZ | JOY_RETURNR | JOY_RETURNU | JOY_RETURNV | JOY_RETURNPOV;
	return joyGetPosEx(JOYSTICKID1 + id, &joynfo) == JOYERR_NOERROR;
}

uint32_t C4GamePad::GetCurrentButtons()
{
	return joynfo.dwButtons;
}

constexpr DWORD GetAxisValue(const JOYINFOEX &info, const int axis) noexcept
{
	assert(Inside(axis, 0, C4GamePad::MaxCalAxis - 1));
	switch (axis)
	{
		case 0: return info.dwXpos;
		case 1: return info.dwYpos;
		case 2: return info.dwZpos;
		case 3: return info.dwRpos;
		case 4: return info.dwUpos;
		case 5: return info.dwVpos;
	}
	return -1;
}

C4GamePad::AxisPos C4GamePad::GetAxisPos(int idAxis)
{
	if (idAxis < 0 || idAxis >= MaxAxis) return Mid; // wrong axis
	// get raw axis data
	if (idAxis < MaxCalAxis)
	{
		uint32_t dwPos = GetAxisValue(joynfo, idAxis);
		// evaluate axis calibration
		if (fAxisCalibrated[idAxis])
		{
			// update it
			dwAxisMin[idAxis] = std::min<uint32_t>(dwAxisMin[idAxis], dwPos);
			dwAxisMax[idAxis] = std::max<uint32_t>(dwAxisMax[idAxis], dwPos);
			// Calculate center
			uint32_t dwCenter = (dwAxisMin[idAxis] + dwAxisMax[idAxis]) / 2;
			// Trigger range is 30% off center
			uint32_t dwRange = (dwAxisMax[idAxis] - dwCenter) / 3;
			if (dwPos < dwCenter - dwRange) return Low;
			if (dwPos > dwCenter + dwRange) return High;
		}
		else
		{
			// init it
			dwAxisMin[idAxis] = dwAxisMax[idAxis] = dwPos;
			fAxisCalibrated[idAxis] = true;
		}
	}
	else
	{
		// It's a POV head
		uint32_t dwPos = POV2Position(joynfo.dwPOV, idAxis == AxisPOV::Y);
		if (dwPos > 130) return High; else if (dwPos < 70) return Low;
	}
	return Mid;
}

void C4GamePad::IncRef()
{
	++iRefCount;
}

bool C4GamePad::DecRef()
{
	if (!--iRefCount)
	{
		delete this;
		return false;
	}

	return true;
}

C4GamePadControl *C4GamePadControl::pInstance = nullptr;

C4GamePadControl::C4GamePadControl()
{
	iNumGamepads = 0;
	// singleton
	if (!pInstance) pInstance = this;
}

C4GamePadControl::~C4GamePadControl()
{
	if (pInstance == this) pInstance = nullptr;
	Clear();
}

void C4GamePadControl::Clear()
{
	for (int i = 0; i < C4GamePad::MaxGamePad; ++i)
		while (Gamepads[i]) Gamepads[i]->DecRef();

	iNumGamepads = 0;
}

void C4GamePadControl::OpenGamepad(int id)
{
	if (!Inside(id, 0, C4GamePad::MaxGamePad - 1)) return;

	if (!(Gamepads[id]))
	{
		Gamepads[id] = new C4GamePad{id};
		++iNumGamepads;
	}
	else
	{
		Gamepads[id]->IncRef();
	}
}

void C4GamePadControl::CloseGamepad(int id)
{
	if (!Inside(id, 0, C4GamePad::MaxGamePad - 1)) return;

	if (!Gamepads[id]->DecRef())
	{
		Gamepads[id] = nullptr;
		--iNumGamepads;
	}
}

int C4GamePadControl::GetGamePadCount()
{
	JOYINFOEX joy{};
	joy.dwSize = sizeof(JOYINFOEX); joy.dwFlags = JOY_RETURNALL;
	int iCnt = 0;
	while (iCnt < C4GamePad::MaxGamePad && ::joyGetPosEx(iCnt, &joy) == JOYERR_NOERROR) ++iCnt;
	return iCnt;
}

const int MaxGamePadButton = 22;

void C4GamePadControl::Execute()
{
	// Get gamepad inputs
	for (auto &pad : Gamepads)
	{
		if (!pad || !pad->Update()) continue;
		for (int iAxis = 0; iAxis < C4GamePad::MaxAxis; ++iAxis)
		{
			C4GamePad::AxisPos eAxisPos = pad->GetAxisPos(iAxis), ePrevAxisPos = pad->AxisPosis[iAxis];
			// Evaluate changes and pass single controls
			// this is a generic Gamepad-control: Create events
			if (eAxisPos != ePrevAxisPos)
			{
				pad->AxisPosis[iAxis] = eAxisPos;
				if (ePrevAxisPos != C4GamePad::Mid)
					Game.DoKeyboardInput(KEY_Gamepad(pad->GetID(), KEY_JOY_Axis(iAxis, (ePrevAxisPos == C4GamePad::High))), KEYEV_Up, false, false, false, false);
				if (eAxisPos != C4GamePad::Mid)
					Game.DoKeyboardInput(KEY_Gamepad(pad->GetID(), KEY_JOY_Axis(iAxis, (eAxisPos == C4GamePad::High))), KEYEV_Down, false, false, false, false);
			}
		}

		const uint32_t Buttons = pad->GetCurrentButtons();
		const uint32_t PrevButtons = pad->Buttons;
		if (Buttons != PrevButtons)
		{
			pad->Buttons = Buttons;
			for (int iButton = 0; iButton < MaxGamePadButton; ++iButton)
				if ((Buttons & (1 << iButton)) != (PrevButtons & (1 << iButton)))
				{
					bool fRelease = ((Buttons & (1 << iButton)) == 0);
					Game.DoKeyboardInput(KEY_Gamepad(pad->GetID(), KEY_JOY_Button(iButton)), fRelease ? KEYEV_Up : KEYEV_Down, false, false, false, false);
				}
		}
	}
}

C4GamePadOpener::C4GamePadOpener(int iGamepad)
{
	assert(C4GamePadControl::pInstance);
	this->iGamePad = iGamepad;
	C4GamePadControl::pInstance->OpenGamepad(iGamePad);
}

C4GamePadOpener::~C4GamePadOpener()
{
	if (C4GamePadControl::pInstance)
		C4GamePadControl::pInstance->CloseGamepad(iGamePad);
}

void C4GamePadOpener::SetGamePad(int iNewGamePad)
{
	if (iNewGamePad == iGamePad) return;
	assert(C4GamePadControl::pInstance);
	C4GamePadControl::pInstance->CloseGamepad(iGamePad);
	C4GamePadControl::pInstance->OpenGamepad(iGamePad = iNewGamePad);
}

#elif defined(USE_SDL_FOR_GAMEPAD)

#include <SDL.h>

C4GamePadControl::C4GamePadControl() : controllerSubsystem(SDL_INIT_GAMECONTROLLER)
{
	SDL_JoystickEventState(SDL_ENABLE);
	SDL_GameControllerEventState(SDL_ENABLE);
	for (int i = 0; i < SDL_NumJoysticks(); ++i) AddDevice(i);
}

C4GamePadControl::~C4GamePadControl() = default;

// SDL's main loop forwards device and input events, including in modal dialogs.
void C4GamePadControl::Execute() {}

void C4GamePadControl::AddDevice(int index)
{
	if (index < 0 || index >= SDL_NumJoysticks()) return;
	Device device;
	if (SDL_IsGameController(index)) device.controller.reset(SDL_GameControllerOpen(index));
	SDL_Joystick *joystick;
	if (device.controller)
		joystick = SDL_GameControllerGetJoystick(device.controller.get());
	else
	{
		device.joystick.reset(SDL_JoystickOpen(index));
		joystick = device.joystick.get();
	}
	if (!joystick) return;
	auto id = SDL_JoystickInstanceID(joystick);
	if (id < 0 || devices.contains(id)) return;

	char guid[33];
	SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(joystick), guid, sizeof(guid));
	device.identity = guid;
	const char *detail = nullptr;
#if SDL_VERSION_ATLEAST(2, 0, 14)
	detail = SDL_JoystickGetSerial(joystick);
#endif
#if SDL_VERSION_ATLEAST(2, 24, 0)
	if (!detail || !*detail)
	{
		detail = SDL_JoystickPath(joystick);
		if (detail && *detail) device.identity += std::string("/path/") + detail;
		detail = nullptr;
	}
#endif
	if (detail && *detail) device.identity += std::string("/serial/") + detail;
	const char *name = SDL_JoystickName(joystick);
	device.name = name ? name : "Gamepad";
	devices.emplace(id, std::move(device));
	FillSlots();
}

C4GamePadControl::Device *C4GamePadControl::FindSlot(int slot)
{
	for (auto &[id, device] : devices)
		if (device.slot == slot) return &device;
	return nullptr;
}

void C4GamePadControl::FillSlots()
{
	// Only a deliberate assignment reserves a slot across sessions. Other
	// devices can immediately use any remaining slot in connection order.
	for (auto &[id, device] : devices)
	{
		if (device.slot >= 0) continue;
		int available = -1, modelSlot = -1, modelMatches = 0;
		// Some backends change their path after reconnect. A single saved
		// controller of that model can still be recognized by GUID.
		const auto guid = std::string_view(device.identity).substr(0, 32);
		for (int slot = 0; slot < C4ConfigMaxGamepads; ++slot)
		{
			const auto &preferred = Config.Gamepads[slot].Device;
			const bool sameModel = preferred.starts_with(guid) && preferred.find("/serial/") == std::string::npos;
			if (sameModel) ++modelMatches;
			if (FindSlot(slot)) continue;
			if (sameModel) modelSlot = slot;
			if (preferred == device.identity) { device.slot = slot; break; }
			if (available < 0 && preferred.empty()) available = slot;
		}
		if (device.slot >= 0) continue;
		device.slot = (modelMatches == 1 && modelSlot >= 0 && device.identity.find("/serial/") == std::string::npos)
			? modelSlot : available;
	}
}

const char *C4GamePadControl::GetDeviceName(int slot) const
{
	for (const auto &[id, device] : devices)
		if (device.slot == slot) return device.name.c_str();
	return nullptr;
}

static void ReleaseKeys(int slot, const std::map<uint8_t, unsigned> &held)
{
	for (const auto &[key, sources] : held)
		Game.DoKeyboardInput(KEY_Gamepad(slot, key), KEYEV_Up, false, false, false, false);
}

void C4GamePadControl::ReleaseSlot(int slot)
{
	if (slot < 0) return;
	if (auto *device = FindSlot(slot)) ReleaseKeys(slot, std::exchange(device->held, {}));
}

void C4GamePadControl::AssignDevice(SDL_JoystickID id, int slot)
{
	const auto it = devices.find(id);
	if (it == devices.end() || !Inside(slot, 0, C4ConfigMaxGamepads - 1)) return;
	auto &device = it->second;
	if (device.slot == slot)
	{
		Config.Gamepads[slot].Device = device.identity;
		return;
	}

	const int old = device.slot;
	auto held = std::exchange(device.held, {});
	decltype(held) displacedKeys;
	auto *other = FindSlot(slot);
	if (old >= 0) Config.Gamepads[old].Device = other ? other->identity : Config.Gamepads[slot].Device;
	if (other)
	{
		displacedKeys.swap(other->held);
		other->slot = old;
	}
	device.slot = slot;
	Config.Gamepads[slot].Device = device.identity;
	FillSlots();
	// Releasing a GUI button may enter another event loop. Finish swapping
	// before dispatch and keep the old key state independent of device lifetime.
	ReleaseKeys(old, held);
	ReleaseKeys(slot, displacedKeys);
}

void C4GamePadControl::CaptureDevice(std::function<void(SDL_JoystickID)> callback)
{
	captureButton.reset();
	capture = std::move(callback);
}

void C4GamePadControl::SetKey(SDL_JoystickID id, uint8_t key, bool down, unsigned source)
{
	auto it = devices.find(id);
	if (it == devices.end() || it->second.slot < 0 || (down && capture)) return;
	auto &held = it->second.held;
	const auto prev = held.find(key);
	const unsigned before = prev == held.end() ? 0 : prev->second;
	const unsigned after = down ? before | source : before & ~source;
	if (after == before) return;
	if (after) held[key] = after; else held.erase(prev);
	if (!!before != !!after)
		Game.DoKeyboardInput(KEY_Gamepad(it->second.slot, key), down ? KEYEV_Down : KEYEV_Up, false, false, false, false);
}

void C4GamePadControl::Axis(SDL_JoystickID id, uint8_t axis, int value)
{
	if (axis >= 16) return;
	constexpr int pressThreshold = 13337;
	constexpr int releaseThreshold = 10000;
	auto device = devices.find(id);
	if (device == devices.end()) return;
	auto isAnalogDirectionHeld = [&](uint8_t key)
	{
		auto held = device->second.held.find(key);
		return held != device->second.held.end() && (held->second & 1);
	};
	const uint8_t negative = KEY_JOY_Axis(axis, false);
	const uint8_t positive = KEY_JOY_Axis(axis, true);
	const bool negativeHeld = isAnalogDirectionHeld(negative);
	const bool positiveHeld = isAnalogDirectionHeld(positive);
	// Keep the current direction until it returns inside the smaller release
	// zone. A new direction must cross the larger press threshold, avoiding
	// flicker when an analog stick rests near the edge of the dead zone.
	if (negativeHeld && value > -releaseThreshold) SetKey(id, negative, false);
	if (positiveHeld && value < releaseThreshold) SetKey(id, positive, false);
	if (!negativeHeld && value <= -pressThreshold)
	{
		SetKey(id, positive, false);
		SetKey(id, negative, true);
	}
	else if (!positiveHeld && value >= pressThreshold)
	{
		SetKey(id, negative, false);
		SetKey(id, positive, true);
	}
}

void C4GamePadControl::FeedEvent(const SDL_Event &event)
{
	SDL_JoystickID id;
	bool mapped = false;
	switch (event.type)
	{
	case SDL_JOYDEVICEADDED: AddDevice(event.jdevice.which); return;
	case SDL_JOYDEVICEREMOVED:
		if (auto it = devices.find(event.jdevice.which); it != devices.end())
		{
			auto removed = devices.extract(it);
			if (captureButton && captureButton->first == event.jdevice.which) captureButton.reset();
			FillSlots();
			ReleaseKeys(removed.mapped().slot, removed.mapped().held);
		}
		return;
	case SDL_JOYAXISMOTION: id = event.jaxis.which; break;
	case SDL_JOYHATMOTION: id = event.jhat.which; break;
	case SDL_JOYBALLMOTION: id = event.jball.which; break;
	case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP: id = event.jbutton.which; break;
	case SDL_CONTROLLERAXISMOTION: id = event.caxis.which; mapped = true; break;
	case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP: id = event.cbutton.which; mapped = true; break;
	default: return;
	}

	auto it = devices.find(id);
	if (it == devices.end()) return;
	if (capture)
	{
		// Capture the raw click even from a waiting fifth controller. Completing
		// on release keeps this click from operating the newly assigned slot.
		if (event.type == SDL_JOYBUTTONDOWN) captureButton.emplace(id, event.jbutton.button);
		if (event.type == SDL_JOYBUTTONUP && captureButton == std::pair{id, event.jbutton.button})
		{
			captureButton.reset();
			capture(id);
			return;
		}
		// Previously held inputs may be released while the dialog is open.
		// SetKey suppresses new presses until capture ends.
	}
	const auto &device = it->second;
	if (device.slot < 0 || mapped != (device.controller && Config.Gamepads[device.slot].StandardLayout)) return;
	switch (event.type)
	{
	case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
	{
		const bool down = event.type == SDL_CONTROLLERBUTTONDOWN;
		switch (event.cbutton.button)
		{
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  SetKey(id, KEY_JOY_Axis(0, false), down, 2); break;
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: SetKey(id, KEY_JOY_Axis(0, true), down, 2); break;
		case SDL_CONTROLLER_BUTTON_DPAD_UP:    SetKey(id, KEY_JOY_Axis(1, false), down, 2); break;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  SetKey(id, KEY_JOY_Axis(1, true), down, 2); break;
		default: SetKey(id, KEY_JOY_Button(event.cbutton.button), down); break;
		}
		break;
	}
	case SDL_CONTROLLERAXISMOTION: Axis(id, event.caxis.axis, event.caxis.value); break;
	case SDL_JOYAXISMOTION: Axis(id, event.jaxis.axis, event.jaxis.value); break;
	case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP:
		if (event.jbutton.button < 32) SetKey(id, KEY_JOY_Button(event.jbutton.button), event.type == SDL_JOYBUTTONDOWN);
		break;
	case SDL_JOYHATMOTION:
		if (event.jhat.hat < 3)
		{
			const int axis = 6 + event.jhat.hat * 2;
			const int hat = event.jhat.value;
			Axis(id, axis, ((hat & SDL_HAT_RIGHT) != 0) * 32767 - ((hat & SDL_HAT_LEFT) != 0) * 32767);
			Axis(id, axis + 1, ((hat & SDL_HAT_DOWN) != 0) * 32767 - ((hat & SDL_HAT_UP) != 0) * 32767);
		}
		break;
	case SDL_JOYBALLMOTION:
		if (event.jball.ball < 2)
		{
			const int axis = 12 + event.jball.ball * 2;
			auto pulse = [&](int axis, int delta) {
				if (!delta) return;
				SetKey(id, KEY_JOY_Axis(axis, delta > 0), true);
				SetKey(id, KEY_JOY_Axis(axis, delta > 0), false);
			};
			pulse(axis, event.jball.xrel);
			pulse(axis + 1, event.jball.yrel);
		}
		break;
	}
}

const char *C4GamePadControl::GetButtonGlyph(int slot, C4KeyCode key) const
{
	if (!UsesStandardLayout(slot)) return nullptr;
	const bool playstation = UsesPlayStationLayout(slot);
	if (Key_IsGamepadAxis(key))
	{
		switch (Key_GetGamepadAxisIndex(key))
		{
		case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return playstation ? "L2" : "LT";
		case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return playstation ? "R2" : "RT";
		default: return nullptr;
		}
	}
	if (!Key_IsGamepadButton(key)) return nullptr;
	switch (Key_GetGamepadButtonIndex(key))
	{
	case SDL_CONTROLLER_BUTTON_A: return playstation ? "×" : "A";
	case SDL_CONTROLLER_BUTTON_B: return playstation ? "○" : "B";
	case SDL_CONTROLLER_BUTTON_X: return playstation ? "□" : "X";
	case SDL_CONTROLLER_BUTTON_Y: return playstation ? "△" : "Y";
	case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return playstation ? "L1" : "LB";
	case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return playstation ? "R1" : "RB";
	case SDL_CONTROLLER_BUTTON_BACK: return playstation ? "SH" : "BACK";
	case SDL_CONTROLLER_BUTTON_START: return playstation ? "OPT" : "MENU";
	default: return nullptr;
	}
}

bool C4GamePadControl::UsesPlayStationLayout(int slot) const
{
	for (const auto &[id, device] : devices)
		if (device.slot == slot && device.controller)
		{
			const auto type = SDL_GameControllerGetType(device.controller.get());
			return type == SDL_CONTROLLER_TYPE_PS3 || type == SDL_CONTROLLER_TYPE_PS4 || type == SDL_CONTROLLER_TYPE_PS5;
		}
	return false;
}

bool C4GamePadControl::OtherBindingHeld(C4KeyCode key, int action) const
{
	if (!Key_IsGamepad(key)) return false;
	const int slot = Key_GetGamepad(key);
	if (slot >= C4ConfigMaxGamepads) return false;
	const auto &pad = Config.Gamepads[slot];
	const int pressed = static_cast<int>(key);
	const int other = pressed == pad.Button[action] ? pad.AlternateButton[action] :
	                  pressed == pad.AlternateButton[action] ? pad.Button[action] : -1;
	if (other < 0 || other == pressed || Key_GetGamepad(other) != slot) return false;
	for (const auto &[id, device] : devices)
		if (device.slot == slot) return device.held.contains(Key_GetGamepadButton(other));
	return false;
}

bool C4GamePadControl::UsesStandardLayout(int slot) const
{
	if (!Inside(slot, 0, C4ConfigMaxGamepads - 1) || !Config.Gamepads[slot].StandardLayout) return false;
	for (const auto &[id, device] : devices)
		if (device.slot == slot) return device.controller != nullptr;
	return true; // show the standard layout when configuring an empty slot
}

const char *C4GamePadControl::GetButtonName(C4KeyCode key) const
{
	const auto slot = Key_GetGamepad(key);
	if (!UsesStandardLayout(slot)) return nullptr;

	if (Key_IsGamepadButton(key))
	{
		static constexpr const char *names[] = {"A / Cross", "B / Circle", "X / Square", "Y / Triangle",
			"Back / Share", "Guide / PS", "Menu / Options", "LS / L3", "RS / R3", "LB / L1", "RB / R1"};
		const auto button = Key_GetGamepadButtonIndex(key);
		if (button < std::size(names)) return names[button];
	}
	if (Key_IsGamepadAxis(key))
	{
		const bool high = Key_IsGamepadAxisHigh(key);
		switch (Key_GetGamepadAxisIndex(key))
		{
		case SDL_CONTROLLER_AXIS_LEFTX: return high ? "Right" : "Left";
		case SDL_CONTROLLER_AXIS_LEFTY: return high ? "Down" : "Up";
		case SDL_CONTROLLER_AXIS_RIGHTX: return high ? "RS Right" : "RS Left";
		case SDL_CONTROLLER_AXIS_RIGHTY: return high ? "RS Down" : "RS Up";
		case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return "LT / L2";
		case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return "RT / R2";
		}
	}
	return nullptr;
}

int C4GamePadControl::GetGamePadCount() { return static_cast<int>(devices.size()); }

// On SDL, the application owns all handles so devices can be claimed at any time.
C4GamePadOpener::C4GamePadOpener(int) {}
C4GamePadOpener::~C4GamePadOpener() = default;
void C4GamePadOpener::SetGamePad(int) {}

#else

// Dedicated server and everything else with neither Win32 nor SDL.

C4GamePadControl::C4GamePadControl() { LogNTr(spdlog::level::warn, "Engine without Gamepad support"); }
C4GamePadControl::~C4GamePadControl() {}
void C4GamePadControl::Execute() {}
int C4GamePadControl::GetGamePadCount() { return 0; }

C4GamePadOpener::C4GamePadOpener(int iGamepad) {}
C4GamePadOpener::~C4GamePadOpener() {}
void C4GamePadOpener::SetGamePad(int iGamepad) {}

#endif // _WIN32
