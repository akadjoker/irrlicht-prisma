// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_ZEN_DEVICE_

#include "CIrrDeviceZen.h"
#include "CPrismaDriver.h"
#include "CLogger.h"
#include "COSOperator.h"
#include "os.h"
#include "IImage.h"
#include "IEventReceiver.h"
#include "ISceneManager.h"
#include "IGUIEnvironment.h"
#include "SIrrCreationParameters.h"
#include "Keycodes.h"
#include <stdlib.h>
#include <string.h>
#ifndef _IRR_WINDOWS_API_
#include <sys/utsname.h>
#endif

namespace irr
{

namespace
{
	const char* environment(const char* name)
	{
		const char* value = getenv(name);
		return (value && *value) ? value : 0;
	}

	const char* const* noInstanceExtensions(void*, uint32_t* count)
	{
		*count = 0;
		return 0;
	}

	const char* const* windowInstanceExtensions(void*, uint32_t* count)
	{
		return vulkan_instance_extensions(count);
	}

	bool makeCurrent(void* user)
	{
		window_make_current(static_cast<PlatformWindow*>(user));
		return true;
	}

	void swapBuffers(void* user)
	{
		window_swap(static_cast<PlatformWindow*>(user));
	}

	void platformLog(LogLevel level, const char* message, void*)
	{
		const ELOG_LEVEL ll = level >= LOGLEVEL_ERROR ? ELL_ERROR :
			level == LOGLEVEL_WARN ? ELL_WARNING : ELL_INFORMATION;
		os::Printer::log(message, ll);
	}

	core::stringc toUTF8(const wchar_t* text)
	{
		core::stringc out;
		for (; text && *text; ++text)
		{
			const u32 c = (u32)*text;
			if (c < 0x80)
				out.append((c8)c);
			else if (c < 0x800)
			{
				out.append((c8)(0xC0 | (c >> 6)));
				out.append((c8)(0x80 | (c & 0x3F)));
			}
			else if (c < 0x10000)
			{
				out.append((c8)(0xE0 | (c >> 12)));
				out.append((c8)(0x80 | ((c >> 6) & 0x3F)));
				out.append((c8)(0x80 | (c & 0x3F)));
			}
			else
			{
				out.append((c8)(0xF0 | (c >> 18)));
				out.append((c8)(0x80 | ((c >> 12) & 0x3F)));
				out.append((c8)(0x80 | ((c >> 6) & 0x3F)));
				out.append((c8)(0x80 | (c & 0x3F)));
			}
		}
		return out;
	}
}


CIrrDeviceZen::CIrrDeviceZen(const SIrrlichtCreationParameters& param)
	: CIrrDeviceStub(param), Window(0), PrismaDriver(0),
	Width(param.WindowSize.Width), Height(param.WindowSize.Height),
	MouseX(0), MouseY(0), MouseButtonStates(0),
	Headless(false), Resizable(false), FrameLimit(0), RunCount(0), StartTime(0), Saved(false)
{
	#ifdef _DEBUG
	setDebugName("CIrrDeviceZen");
	#endif

	const char* headlessValue = environment("IRR_HEADLESS");
	Headless = headlessValue && strcmp(headlessValue, "0") != 0;
	if (const char* frames = environment("IRR_FRAMES"))
		FrameLimit = (u32)strtoul(frames, 0, 10);
	if (Headless && !FrameLimit)
		FrameLimit = 1;
	if (const char* save = environment("IRR_SAVE"))
		SaveFile = save;

	core::stringc osversion("Unknown");
#ifndef _IRR_WINDOWS_API_
	struct utsname info;
	if (uname(&info) == 0)
	{
		osversion = info.sysname;
		osversion += " ";
		osversion += info.release;
	}
#else
	osversion = "Windows";
#endif
	Operator = new COSOperator(osversion);
	os::Printer::log(osversion.c_str(), ELL_INFORMATION);

	log_set_callback(platformLog, 0);

	if (Headless)
	{
		os::Timer::setManualRealTime(0);
		os::Timer::initTimer(false);
		os::Timer::setTime(0);
	}

	if (CreationParams.DriverType != video::EDT_NULL)
	{
		if (!Headless && !createWindow())
			return;
		createDriver();
		if (!VideoDriver)
			return;
	}
	else
		VideoDriver = video::createNullDriver(FileSystem, CreationParams.WindowSize);

	if (Window)
		StartTime = time_seconds();

	CursorControl = new CCursorControl(this);
	createVideoModeList();
	createGUIAndScene();
}


CIrrDeviceZen::~CIrrDeviceZen()
{
	saveLastFrame();

	// the driver has to go before the window it draws to
	if (InputReceivingSceneManager)
		InputReceivingSceneManager->drop();
	InputReceivingSceneManager = 0;
	if (GUIEnvironment)
		GUIEnvironment->drop();
	GUIEnvironment = 0;
	if (SceneManager)
		SceneManager->drop();
	SceneManager = 0;
	if (VideoDriver)
		VideoDriver->drop();
	VideoDriver = 0;
	PrismaDriver = 0;

	if (Window)
	{
		window_destroy(Window);
		platform_shutdown();
		Window = 0;
	}
#ifdef IRR_HAS_EGL
	headless::closeSurface(&EglSurface);
	headless::closeContext(&EglContext);
#endif
	log_set_callback(0, 0);
	if (Headless)
		os::Timer::clearManualRealTime();
}


bool CIrrDeviceZen::createWindow()
{
	if (CreationParams.WindowId)
		os::Printer::log("SIrrlichtCreationParameters::WindowId is not supported by this device.", ELL_WARNING);

	if (!platform_init())
	{
		os::Printer::log("Could not initialize the platform", platform_get_error(), ELL_ERROR);
		return false;
	}

	const char* backend = environment("IRR_BACKEND");
	const bool gl = backend ? strcmp(backend, "gl") == 0 : CreationParams.DriverType == video::EDT_PRISMA_OPENGL;

	WindowConfig config;
	memset(&config, 0, sizeof(config));
	config.title = "Irrlicht Engine";
	config.width = (int)Width;
	config.height = (int)Height;
	config.x = WINDOW_POS_CENTERED;
	config.y = WINDOW_POS_CENTERED;
	config.monitor = MONITOR_CURRENT;
	config.mode = CreationParams.Fullscreen ? WINDOW_FULLSCREEN : WINDOW_WINDOWED;
	config.render = gl ? RENDER_GL : RENDER_VULKAN;
	config.gl.profile = GL_PROFILE_CORE;
	config.gl.major = 4;
	config.gl.minor = 6;
	config.resizable = true;
	config.vsync = CreationParams.Vsync;

	Window = window_create(&config);
	if (!Window)
	{
		os::Printer::log("Could not create the window", platform_get_error(), ELL_ERROR);
		platform_shutdown();
		return false;
	}

	int w = 0, h = 0;
	window_get_framebuffer_size(Window, &w, &h);
	Width = (u32)w;
	Height = (u32)h;
	setResizable(false);
	return true;
}


void CIrrDeviceZen::framebufferSize(void* user, uint32_t* width, uint32_t* height)
{
	const CIrrDeviceZen* device = static_cast<const CIrrDeviceZen*>(user);
	int w = (int)device->Width;
	int h = (int)device->Height;
	if (device->Window)
		window_get_framebuffer_size(device->Window, &w, &h);
	*width = (uint32_t)w;
	*height = (uint32_t)h;
}


bool CIrrDeviceZen::createSurface(void* user, void* instance, uint64_t* surface)
{
	return vulkan_create_surface(static_cast<CIrrDeviceZen*>(user)->Window, instance, 0, surface);
}


void CIrrDeviceZen::createDriver()
{
	video::E_DRIVER_TYPE type = CreationParams.DriverType;
	if (type != video::EDT_PRISMA_VULKAN && type != video::EDT_PRISMA_OPENGL && type != video::EDT_OPENGL)
		os::Printer::log("The requested video driver is not part of this build, using prisma.", ELL_INFORMATION);

	bool gl = type == video::EDT_PRISMA_OPENGL;
	if (const char* backend = environment("IRR_BACKEND"))
	{
		if (strcmp(backend, "gl") == 0)
			gl = true;
		else if (strcmp(backend, "vulkan") == 0)
			gl = false;
		else
			os::Printer::log("IRR_BACKEND has to be vulkan or gl", backend, ELL_WARNING);
	}

	prisma::DriverDesc desc;
	desc.type = gl ? prisma::DriverType::OpenGL : prisma::DriverType::Vulkan;
	desc.debug = environment("IRR_GPU_DEBUG") != 0;

	if (Headless)
	{
		if (gl)
		{
#ifdef IRR_HAS_EGL
			if (!headless::openContext(&EglContext, false, desc.debug) ||
					!headless::openSurface(&EglContext, Width, Height, &EglSurface))
			{
				os::Printer::log("Could not create a headless OpenGL context", ELL_ERROR);
				return;
			}
			GLPlatformInfo = headless::glPlatform(&EglSurface);
#else
			os::Printer::log("This build has no headless OpenGL", ELL_ERROR);
			return;
#endif
		}
		else
		{
			// without createSurface prisma draws off screen on the graphics card
			VulkanPlatformInfo.user = this;
			VulkanPlatformInfo.instanceExtensions = noInstanceExtensions;
			VulkanPlatformInfo.framebufferSize = framebufferSize;
		}
	}
	else
	{
		GLPlatformInfo.user = Window;
		GLPlatformInfo.makeCurrent = makeCurrent;
		GLPlatformInfo.swapBuffers = swapBuffers;
		GLPlatformInfo.getProcAddress = gl_proc_address;
		GLPlatformInfo.framebufferSize = [](void* user, uint32_t* width, uint32_t* height)
		{
			int w = 0, h = 0;
			window_get_framebuffer_size(static_cast<PlatformWindow*>(user), &w, &h);
			*width = (uint32_t)w;
			*height = (uint32_t)h;
		};
		VulkanPlatformInfo.user = this;
		VulkanPlatformInfo.instanceExtensions = windowInstanceExtensions;
		VulkanPlatformInfo.createSurface = createSurface;
		VulkanPlatformInfo.framebufferSize = framebufferSize;
	}

	desc.gl = &GLPlatformInfo;
	desc.vulkan = &VulkanPlatformInfo;

	PrismaDriver = video::createPrismaDriver(CreationParams, FileSystem,
		core::dimension2d<u32>(Width, Height), desc);
	VideoDriver = PrismaDriver;
	if (PrismaDriver && Window)
	{
		// on OpenGL the swap interval belongs to the window
		if (gl)
			window_set_vsync(Window, CreationParams.Vsync);
		else
			PrismaDriver->setVSync(CreationParams.Vsync);
	}
}


void CIrrDeviceZen::createVideoModeList()
{
	if (Window)
	{
		const s32 count = monitor_count();
		for (s32 i=0; i<count; ++i)
		{
			MonitorInfo info;
			if (!monitor_get_info(i, &info))
				continue;
			const core::dimension2d<u32> size(info.width, info.height);
			VideoModeList->addMode(size, 32);
			if (info.primary)
				VideoModeList->setDesktop(32, size);
		}
	}
	else
	{
		VideoModeList->addMode(core::dimension2d<u32>(Width, Height), 32);
		VideoModeList->setDesktop(32, core::dimension2d<u32>(Width, Height));
	}
}


bool CIrrDeviceZen::run()
{
	if (Headless)
		os::Timer::setManualRealTime((u32)((u64)RunCount * 1000 / 60));
	os::Timer::tick();
	++RunCount;

	if (Window && !Close)
		handleEvents();

	if (FrameLimit && !Close)
	{
		bool done;
		if (Window)
			done = (PrismaDriver && PrismaDriver->getFrameCount() >= FrameLimit) ||
				time_seconds() - StartTime > 30.0 + FrameLimit / 30.0;
		else
			done = RunCount > FrameLimit;
		if (done)
			Close = true;
	}

	if (Close)
		saveLastFrame();
	return !Close;
}


void CIrrDeviceZen::saveLastFrame()
{
	if (Saved || SaveFile.empty() || !PrismaDriver || !PrismaDriver->getFrameCount())
		return;
	Saved = true;

	video::IImage* image = PrismaDriver->createScreenShot();
	if (image && PrismaDriver->writeImageToFile(image, SaveFile))
		os::Printer::log("Saved", SaveFile.c_str(), ELL_INFORMATION);
	else
		os::Printer::log("Could not save", SaveFile.c_str(), ELL_ERROR);
	if (image)
		image->drop();
}


void CIrrDeviceZen::getScale(f32& x, f32& y) const
{
	int w = 0, h = 0;
	window_get_size(Window, &w, &h);
	x = w > 0 ? (f32)Width / w : 1.f;
	y = h > 0 ? (f32)Height / h : 1.f;
}


void CIrrDeviceZen::postKey(const SEvent& event)
{
	postEventFromUser(event);
}


void CIrrDeviceZen::handleEvents()
{
	window_begin_frame(Window);

	f32 scaleX, scaleY;
	getScale(scaleX, scaleY);

	// The text of a key comes as the event after it, Irrlicht wants both in one.
	SEvent pending;
	bool hasPending = false;

	Event e;
	while (!Close && poll_event(Window, &e))
	{
		if (e.type == EVENT_CHAR)
		{
			if (!hasPending)
			{
				pending.EventType = EET_KEY_INPUT_EVENT;
				pending.KeyInput.Key = (EKEY_CODE)0;
				pending.KeyInput.PressedDown = true;
				pending.KeyInput.Shift = (key_mods(Window) & KEYMOD_SHIFT) != 0;
				pending.KeyInput.Control = (key_mods(Window) & KEYMOD_CTRL) != 0;
			}
			pending.KeyInput.Char = (wchar_t)e.data.codepoint;
			postKey(pending);
			hasPending = false;
			continue;
		}

		if (hasPending)
		{
			postKey(pending);
			hasPending = false;
		}

		SEvent event;
		switch (e.type)
		{
		case EVENT_KEY:
			{
				event.EventType = EET_KEY_INPUT_EVENT;
				event.KeyInput.Key = convertKey(e.data.key.key);
				event.KeyInput.PressedDown = e.data.key.down;
				event.KeyInput.Shift = (e.data.key.mods & KEYMOD_SHIFT) != 0;
				event.KeyInput.Control = (e.data.key.mods & KEYMOD_CTRL) != 0;
				event.KeyInput.Char = 0;
				if (!event.KeyInput.Key)
					break;
				// keys which type a control character
				switch (event.KeyInput.Key)
				{
				case KEY_RETURN: event.KeyInput.Char = 13; break;
				case KEY_BACK: event.KeyInput.Char = 8; break;
				case KEY_TAB: event.KeyInput.Char = 9; break;
				case KEY_ESCAPE: event.KeyInput.Char = 27; break;
				case KEY_DELETE: event.KeyInput.Char = 127; break;
				default: break;
				}
				if (e.data.key.down && !event.KeyInput.Char)
				{
					pending = event;
					hasPending = true;
				}
				else
					postKey(event);
			}
			break;

		case EVENT_MOUSE_MOVE:
		case EVENT_MOUSE_BUTTON:
			{
				MouseX = (s32)(e.data.mouse.x * scaleX);
				MouseY = (s32)(e.data.mouse.y * scaleY);

				event.EventType = EET_MOUSE_INPUT_EVENT;
				event.MouseInput.Event = EMIE_MOUSE_MOVED;
				event.MouseInput.X = MouseX;
				event.MouseInput.Y = MouseY;
				event.MouseInput.Wheel = 0.f;
				event.MouseInput.Shift = (key_mods(Window) & KEYMOD_SHIFT) != 0;
				event.MouseInput.Control = (key_mods(Window) & KEYMOD_CTRL) != 0;

				if (e.type == EVENT_MOUSE_BUTTON)
				{
					const bool down = e.data.mouse.down;
					u32 bit = 0;
					switch (e.data.mouse.button)
					{
					case MOUSE_LEFT:
						bit = EMBSM_LEFT;
						event.MouseInput.Event = down ? EMIE_LMOUSE_PRESSED_DOWN : EMIE_LMOUSE_LEFT_UP;
						break;
					case MOUSE_RIGHT:
						bit = EMBSM_RIGHT;
						event.MouseInput.Event = down ? EMIE_RMOUSE_PRESSED_DOWN : EMIE_RMOUSE_LEFT_UP;
						break;
					case MOUSE_MIDDLE:
						bit = EMBSM_MIDDLE;
						event.MouseInput.Event = down ? EMIE_MMOUSE_PRESSED_DOWN : EMIE_MMOUSE_LEFT_UP;
						break;
					default:
						break;
					}
					if (!bit)
						break;
					if (down)
						MouseButtonStates |= bit;
					else
						MouseButtonStates &= ~bit;
				}
				event.MouseInput.ButtonStates = MouseButtonStates;
				postEventFromUser(event);

				if (event.MouseInput.Event >= EMIE_LMOUSE_PRESSED_DOWN && event.MouseInput.Event <= EMIE_MMOUSE_PRESSED_DOWN)
				{
					const u32 clicks = checkSuccessiveClicks(event.MouseInput.X, event.MouseInput.Y, event.MouseInput.Event);
					if (clicks == 2)
					{
						event.MouseInput.Event = (EMOUSE_INPUT_EVENT)(EMIE_LMOUSE_DOUBLE_CLICK + event.MouseInput.Event-EMIE_LMOUSE_PRESSED_DOWN);
						postEventFromUser(event);
					}
					else if (clicks == 3)
					{
						event.MouseInput.Event = (EMOUSE_INPUT_EVENT)(EMIE_LMOUSE_TRIPLE_CLICK + event.MouseInput.Event-EMIE_LMOUSE_PRESSED_DOWN);
						postEventFromUser(event);
					}
				}
			}
			break;

		case EVENT_MOUSE_WHEEL:
			{
				event.EventType = EET_MOUSE_INPUT_EVENT;
				event.MouseInput.Event = EMIE_MOUSE_WHEEL;
				event.MouseInput.X = MouseX;
				event.MouseInput.Y = MouseY;
				event.MouseInput.Wheel = e.data.wheel.y;
				event.MouseInput.Shift = (key_mods(Window) & KEYMOD_SHIFT) != 0;
				event.MouseInput.Control = (key_mods(Window) & KEYMOD_CTRL) != 0;
				event.MouseInput.ButtonStates = MouseButtonStates;
				if (e.data.wheel.y != 0.f)
					postEventFromUser(event);
			}
			break;

		case EVENT_WINDOW_FB_RESIZE:
			if (e.data.resize.w > 0 && e.data.resize.h > 0 &&
					((u32)e.data.resize.w != Width || (u32)e.data.resize.h != Height))
			{
				Width = (u32)e.data.resize.w;
				Height = (u32)e.data.resize.h;
				getScale(scaleX, scaleY);
				if (VideoDriver)
					VideoDriver->OnResize(core::dimension2d<u32>(Width, Height));
			}
			break;

		case EVENT_WINDOW_CLOSE:
			Close = true;
			break;

		default:
			break;
		}
	}

	if (hasPending)
		postKey(pending);

	if (window_should_close(Window))
		Close = true;
}


EKEY_CODE CIrrDeviceZen::convertKey(int key)
{
	// letters and digits have the same codes on both sides
	if ((key >= KEY_A && key <= KEY_Z) || (key >= KEY_ZERO && key <= KEY_NINE))
		return (EKEY_CODE)key;
	if (key >= ::KEY_F1 && key <= ::KEY_F12)
		return (EKEY_CODE)(irr::KEY_F1 + (key - ::KEY_F1));
	if (key >= KEY_KP_0 && key <= KEY_KP_9)
		return (EKEY_CODE)(KEY_NUMPAD0 + (key - KEY_KP_0));

	switch (key)
	{
	case ::KEY_SPACE: return irr::KEY_SPACE;
	case ::KEY_APOSTROPHE: return KEY_OEM_7;
	case ::KEY_COMMA: return irr::KEY_COMMA;
	case ::KEY_MINUS: return irr::KEY_MINUS;
	case ::KEY_PERIOD: return irr::KEY_PERIOD;
	case KEY_SLASH: return KEY_OEM_2;
	case KEY_SEMICOLON: return KEY_OEM_1;
	case KEY_EQUAL: return KEY_PLUS;
	case KEY_LEFT_BRACKET: return KEY_OEM_4;
	case KEY_BACKSLASH: return KEY_OEM_5;
	case KEY_RIGHT_BRACKET: return KEY_OEM_6;
	case KEY_GRAVE: return KEY_OEM_3;
	case ::KEY_ESCAPE: return irr::KEY_ESCAPE;
	case KEY_ENTER: return KEY_RETURN;
	case KEY_KP_ENTER: return KEY_RETURN;
	case ::KEY_TAB: return irr::KEY_TAB;
	case KEY_BACKSPACE: return KEY_BACK;
	case ::KEY_INSERT: return irr::KEY_INSERT;
	case ::KEY_DELETE: return irr::KEY_DELETE;
	case ::KEY_RIGHT: return irr::KEY_RIGHT;
	case ::KEY_LEFT: return irr::KEY_LEFT;
	case ::KEY_DOWN: return irr::KEY_DOWN;
	case ::KEY_UP: return irr::KEY_UP;
	case KEY_PAGE_UP: return KEY_PRIOR;
	case KEY_PAGE_DOWN: return KEY_NEXT;
	case ::KEY_HOME: return irr::KEY_HOME;
	case ::KEY_END: return irr::KEY_END;
	case KEY_CAPS_LOCK: return KEY_CAPITAL;
	case KEY_NUM_LOCK: return KEY_NUMLOCK;
	case KEY_PRINT_SCREEN: return KEY_SNAPSHOT;
	case ::KEY_PAUSE: return irr::KEY_PAUSE;
	case KEY_KP_DECIMAL: return KEY_DECIMAL;
	case KEY_KP_DIVIDE: return KEY_DIVIDE;
	case KEY_KP_MULTIPLY: return KEY_MULTIPLY;
	case KEY_KP_SUBTRACT: return KEY_SUBTRACT;
	case KEY_KP_ADD: return KEY_ADD;
	case KEY_LEFT_SHIFT: return KEY_LSHIFT;
	case KEY_LEFT_CONTROL: return KEY_LCONTROL;
	case KEY_LEFT_ALT: return KEY_LMENU;
	case KEY_LEFT_SUPER: return KEY_LWIN;
	case KEY_RIGHT_SHIFT: return KEY_RSHIFT;
	case KEY_RIGHT_CONTROL: return KEY_RCONTROL;
	case KEY_RIGHT_ALT: return KEY_RMENU;
	case KEY_RIGHT_SUPER: return KEY_RWIN;
	case ::KEY_MENU: return KEY_APPS;
	case KEY_SCROLL_LOCK: return KEY_SCROLL;
	default: return (EKEY_CODE)0;
	}
}


void CIrrDeviceZen::yield()
{
	time_sleep(0);
}


void CIrrDeviceZen::sleep(u32 timeMs, bool pauseTimer)
{
	const bool wasStopped = Timer ? Timer->isStopped() : true;
	if (pauseTimer && !wasStopped)
		Timer->stop();

	time_sleep(timeMs);

	if (pauseTimer && !wasStopped)
		Timer->start();
}


void CIrrDeviceZen::setWindowCaption(const wchar_t* text)
{
	if (Window)
		window_set_title(Window, toUTF8(text).c_str());
}


bool CIrrDeviceZen::isWindowActive() const
{
	return !Window || (window_is_focused(Window) && !window_is_minimized(Window));
}


bool CIrrDeviceZen::isWindowFocused() const
{
	return !Window || window_is_focused(Window);
}


bool CIrrDeviceZen::isWindowMinimized() const
{
	return Window && window_is_minimized(Window);
}


video::ECOLOR_FORMAT CIrrDeviceZen::getColorFormat() const
{
	return video::ECF_R8G8B8;
}


void CIrrDeviceZen::closeDevice()
{
	Close = true;
}


void CIrrDeviceZen::setResizable(bool resize)
{
	Resizable = resize;
	if (!Window)
		return;
	// a window of one size is one whose limits are that size
	if (resize)
		window_set_size_limits(Window, 0, 0, 0, 0);
	else
	{
		int w = 0, h = 0;
		window_get_size(Window, &w, &h);
		window_set_size_limits(Window, w, h, w, h);
	}
}


void CIrrDeviceZen::minimizeWindow()
{
	if (Window)
		window_minimize(Window);
}


void CIrrDeviceZen::maximizeWindow()
{
	if (Window)
		window_maximize(Window);
}


void CIrrDeviceZen::restoreWindow()
{
	if (Window)
		window_restore(Window);
}


void CIrrDeviceZen::CCursorControl::setVisible(bool visible)
{
	if (visible == IsVisible)
		return;
	IsVisible = visible;
	if (Device->Window)
		mouse_set_mode(Device->Window, visible ? MOUSE_MODE_NORMAL : MOUSE_MODE_HIDDEN);
}


void CIrrDeviceZen::CCursorControl::setPosition(s32 x, s32 y)
{
	if (UseReferenceRect)
	{
		x += ReferenceRect.UpperLeftCorner.X;
		y += ReferenceRect.UpperLeftCorner.Y;
	}
	Device->MouseX = x;
	Device->MouseY = y;
	if (Device->Window)
	{
		f32 scaleX, scaleY;
		Device->getScale(scaleX, scaleY);
		mouse_set_position(Device->Window, core::round32(x / scaleX), core::round32(y / scaleY));
	}
}


void CIrrDeviceZen::CCursorControl::setReferenceRect(core::rect<s32>* rect)
{
	if (rect)
	{
		ReferenceRect = *rect;
		UseReferenceRect = true;

		// prevent division through zero and uneven sizes
		if (!ReferenceRect.getHeight() || ReferenceRect.getHeight()%2)
			ReferenceRect.LowerRightCorner.Y += 1;
		if (!ReferenceRect.getWidth() || ReferenceRect.getWidth()%2)
			ReferenceRect.LowerRightCorner.X += 1;
	}
	else
		UseReferenceRect = false;
}


void CIrrDeviceZen::CCursorControl::setActiveIcon(gui::ECURSOR_ICON iconId)
{
	ActiveIcon = iconId;
	if (!Device->Window)
		return;

	int cursor = CURSOR_DEFAULT;
	switch (iconId)
	{
	case gui::ECI_CROSS: cursor = CURSOR_CROSSHAIR; break;
	case gui::ECI_HAND: cursor = CURSOR_HAND; break;
	case gui::ECI_IBEAM: cursor = CURSOR_IBEAM; break;
	case gui::ECI_NO: cursor = CURSOR_NOT_ALLOWED; break;
	case gui::ECI_SIZEALL: cursor = CURSOR_RESIZE_ALL; break;
	case gui::ECI_SIZENESW: cursor = CURSOR_RESIZE_NESW; break;
	case gui::ECI_SIZENS: cursor = CURSOR_RESIZE_NS; break;
	case gui::ECI_SIZENWSE: cursor = CURSOR_RESIZE_NWSE; break;
	case gui::ECI_SIZEWE: cursor = CURSOR_RESIZE_EW; break;
	default: break;
	}
	mouse_set_cursor(Device->Window, cursor);
}


} // end namespace irr

#endif // _IRR_COMPILE_WITH_ZEN_DEVICE_
