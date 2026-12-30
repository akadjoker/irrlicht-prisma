// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#ifndef __C_IRR_DEVICE_ZEN_H_INCLUDED__
#define __C_IRR_DEVICE_ZEN_H_INCLUDED__

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_ZEN_DEVICE_

#include "CIrrDeviceStub.h"
#include "ICursorControl.h"
#include "platform.h"
#include "prisma/rhi/Types.h"
#ifdef IRR_HAS_EGL
#include "Headless.h"
#endif

namespace irr
{
namespace video
{
	class CPrismaDriver;
}

	//! Device on zen_plataform: window, input and time on every system.
	/** Environment variables: IRR_BACKEND=vulkan|gl chooses the backend,
	IRR_HEADLESS=1 draws without a window and advances the timer 1/60 s per
	frame, IRR_FRAMES=N makes run() return false after N frames (1 when headless
	and unset), IRR_SAVE=file.png saves the last frame and IRR_GPU_DEBUG=1 asks
	for the validation layers. */
	class CIrrDeviceZen : public CIrrDeviceStub
	{
	public:

		CIrrDeviceZen(const SIrrlichtCreationParameters& param);

		virtual ~CIrrDeviceZen();

		virtual bool run();

		virtual void yield();

		virtual void sleep(u32 timeMs, bool pauseTimer);

		virtual void setWindowCaption(const wchar_t* text);

		virtual bool isWindowActive() const;

		virtual bool isWindowFocused() const;

		virtual bool isWindowMinimized() const;

		virtual video::ECOLOR_FORMAT getColorFormat() const;

		virtual void closeDevice();

		virtual void setResizable(bool resize=false);

		virtual void minimizeWindow();

		virtual void maximizeWindow();

		virtual void restoreWindow();

		virtual E_DEVICE_TYPE getType() const
		{
			return EIDT_ZEN;
		}

		class CCursorControl : public gui::ICursorControl
		{
		public:

			CCursorControl(CIrrDeviceZen* dev)
				: Device(dev), IsVisible(true), UseReferenceRect(false)
			{
			}

			virtual void setVisible(bool visible);

			virtual bool isVisible() const
			{
				return IsVisible;
			}

			virtual void setPosition(const core::position2d<f32> &pos)
			{
				setPosition(pos.X, pos.Y);
			}

			virtual void setPosition(f32 x, f32 y)
			{
				if (!UseReferenceRect)
					setPosition(core::round32(x*Device->Width), core::round32(y*Device->Height));
				else
					setPosition(core::round32(x*ReferenceRect.getWidth()), core::round32(y*ReferenceRect.getHeight()));
			}

			virtual void setPosition(const core::position2d<s32> &pos)
			{
				setPosition(pos.X, pos.Y);
			}

			virtual void setPosition(s32 x, s32 y);

			virtual const core::position2d<s32>& getPosition()
			{
				updateCursorPos();
				return CursorPos;
			}

			virtual core::position2d<f32> getRelativePosition()
			{
				updateCursorPos();

				if (!UseReferenceRect)
					return core::position2d<f32>(CursorPos.X / (f32)Device->Width,
						CursorPos.Y / (f32)Device->Height);

				return core::position2d<f32>(CursorPos.X / (f32)ReferenceRect.getWidth(),
						CursorPos.Y / (f32)ReferenceRect.getHeight());
			}

			virtual void setReferenceRect(core::rect<s32>* rect=0);

			virtual void setActiveIcon(gui::ECURSOR_ICON iconId);

			virtual gui::ECURSOR_ICON getActiveIcon() const
			{
				return ActiveIcon;
			}

		private:

			void updateCursorPos()
			{
				CursorPos.X = Device->MouseX;
				CursorPos.Y = Device->MouseY;

				if (UseReferenceRect)
					CursorPos -= ReferenceRect.UpperLeftCorner;
			}

			CIrrDeviceZen* Device;
			core::position2d<s32> CursorPos;
			core::rect<s32> ReferenceRect;
			gui::ECURSOR_ICON ActiveIcon = gui::ECI_NORMAL;
			bool IsVisible;
			bool UseReferenceRect;
		};

	private:

		bool createWindow();
		void createDriver();
		void createVideoModeList();
		void handleEvents();
		void postKey(const SEvent& event);
		void saveLastFrame();
		//! pixels per screen coordinate of the window
		void getScale(f32& x, f32& y) const;
		static EKEY_CODE convertKey(int key);

		static void framebufferSize(void* user, uint32_t* width, uint32_t* height);
		static bool createSurface(void* user, void* instance, uint64_t* surface);

		PlatformWindow* Window;
		video::CPrismaDriver* PrismaDriver;

		u32 Width, Height;
		s32 MouseX, MouseY;
		u32 MouseButtonStates;

		bool Headless;
		bool Resizable;
		u32 FrameLimit;
		u32 RunCount;
		f64 StartTime;
		core::stringc SaveFile;
		bool Saved;

		prisma::GLPlatform GLPlatformInfo;
		prisma::VulkanPlatform VulkanPlatformInfo;
#ifdef IRR_HAS_EGL
		headless::Context EglContext;
		headless::Surface EglSurface;
#endif
	};

} // end namespace irr

#endif // _IRR_COMPILE_WITH_ZEN_DEVICE_
#endif // __C_IRR_DEVICE_ZEN_H_INCLUDED__
