#pragma once
#include "framework.hpp"
#include "cpprt.hpp"
#include "DwmSettings.hpp"
#include "UxMitigation.hpp"

namespace OpenGlass::Shared
{
	// TEMPORARY DIAGNOSTIC: stamped into every log file by GlassEngine::Startup so a log can be
	// attributed to one exact binary. Bump this for every build that gets handed to a tester.
#define OPENGLASS_DIAG_TAG "native-caption-backdrop"

	inline bool g_energySaverActive{ false };
	inline bool g_transparencyEnabled{ true };

	inline enum class GlassType : UINT
	{
		Blur,
		Aero,

		Invalid = 0xFFFFFFFF
	} g_type{ 0 };
	inline enum ReflectionPolicy : UINT
	{
		NonClient = 1 << 0,
		LivePreview = 1 << 2,
		AnimatedGlassSheet = 1 << 3,
	} g_reflectionPolicy{ 0 };

	inline bool g_disableOnBattery{ true };
	inline bool g_overrideAccent{ false };
	inline DWORD g_uxMitigationFlags{ UxMitigation::DefaultFlags };
	inline bool g_disableModernBorders{ false };
	inline int g_roundRectRadius{};
	inline float g_blurAmount{};
	inline D2D1_GAUSSIANBLUR_OPTIMIZATION g_blurOptimization{};
	inline float g_glassOpacity{};
	inline float g_glassOpacityInactive{};
	inline bool g_useD3DRendering{};

	inline D2D1_COLOR_F g_color{};
	inline D2D1_COLOR_F g_colorInactive{};

	// vista: 1.f
	// w7: 1.f
	inline float g_colorizationOpacity{};
	// vista: 0.55f
	// w7: 0.4f
	inline float g_colorizationOpacityInactive{};
	// vista: 0.75f
	// w7: 1.f
	inline float g_colorizationOpacityMaximized{};
	// vista: 0.75f
	// w7: 0.4f
	inline float g_colorizationOpacityInactiveMaximized{};

	inline float g_glowOpacity{};
	inline float g_glowOpacityInactive{};
	inline float g_glowOpacityMaximized{};
	inline float g_glowOpacityInactiveMaximized{};

	inline enum OpaqueBlendPriority : UINT
	{
		Vista,
		Win7
	} g_opaqueBlendPriority{ 0 };
	inline bool g_opaqueBlend{};
	inline D2D1_COLOR_F g_colorizationBaseTransparent{};
	inline D2D1_COLOR_F g_colorizationBaseOpaque{};
	inline D2D1_COLOR_F g_colorizationBaseMaximized{};

	inline float g_colorBalance{};
	inline float g_afterglowBalance{};
	inline float g_blurBalance{};
	inline D2D1_COLOR_F g_afterglow{};

	inline BITMAPINFO g_textGlowBitmapInfo{};
	inline PVOID g_textGlowBitmapPixels{};
	inline wil::unique_hbitmap g_textGlowBitmap{};
	inline int g_textGlowMode{};
	inline bool g_dontDeflateInactiveFrameGeometry{ true };
	inline std::optional<LONG> g_captionHeight{};

	inline float g_reflectionIntensity{};
	inline float g_reflectionOpacity{};
	inline float g_reflectionOpacityInactive{};
	inline float g_reflectionOpacityMaximized{};
	inline float g_reflectionOpacityInactiveMaximized{};

	inline float g_reflectionParallaxIntensity{};
	inline std::wstring g_reflectionTexturePath{};

	inline float g_materialIntensity{};
	inline std::wstring g_materialTexturePath{};

	enum DisabledHooks : UINT
	{
		DisabledHooks_CaptionTextHandler,
		DisabledHooks_AccentOverrider,
		DisabledHooks_GlassFrameHandler,
		DisabledHooks_GlassReflectionHandler,
		DisabledHooks_CaptionMetricsTweaker,
	};
	inline std::bitset<8> g_disabledHooks{};

	FORCEINLINE bool IsTransparencyDisabled()
	{
		return DwmSettings::IsTransparencyDisabled(g_opaqueBlend, g_transparencyEnabled, g_energySaverActive, g_disableOnBattery);
	}
	FORCEINLINE bool IsGlassFullyOpaque(
		float alpha,
		float blurBalance,
		float afterglowBalance
	)
	{
		if (
			g_type == GlassType::Blur &&
			alpha == 1.f
		)
		{
			return true;
		}
		// uDWM!CCapturedGlassColorizationParameters::IsGlassFullyOpaque (Windows 7)
		if (
			g_type == GlassType::Aero &&
			blurBalance == 0.f &&
			afterglowBalance == 0.f
		)
		{
			return true;
		}

		return false;
	}

	// TEMPORARY DIAGNOSTIC: append one timestamped line to the shared diagnostic log, which the
	// investigation build reads instead of guessing at window state. Delete this block and every
	// DiagLog call once the investigation closes.
	//
	// The log lives in the symbol cache because the installer grants the Window Manager group
	// write access there; %ProgramData%\OpenGlass itself is read-only for that group, so a log
	// written next to it silently failed to open.
	inline void DiagLog(PCSTR format, ...) noexcept
	{
		char body[1024]{};
		va_list arguments;
		va_start(arguments, format);
		const auto bodyLength = _vsnprintf_s(body, sizeof(body) - 1, _TRUNCATE, format, arguments);
		va_end(arguments);
		if (bodyLength <= 0)
		{
			return;
		}

		SYSTEMTIME now{};
		GetLocalTime(&now);
		char line[1200]{};
		const auto length = _snprintf_s(
			line,
			sizeof(line) - 1,
			_TRUNCATE,
			"%02u:%02u:%02u.%03u pid=%lu %s\n",
			static_cast<unsigned>(now.wHour),
			static_cast<unsigned>(now.wMinute),
			static_cast<unsigned>(now.wSecond),
			static_cast<unsigned>(now.wMilliseconds),
			static_cast<unsigned long>(GetCurrentProcessId()),
			body
		);
		if (length <= 0)
		{
			return;
		}

		const HANDLE file = CreateFileW(
			L"C:\\ProgramData\\OpenGlass\\symbols\\OpenGlass-diag.log",
			FILE_APPEND_DATA,
			FILE_SHARE_READ | FILE_SHARE_WRITE,
			nullptr,
			OPEN_ALWAYS,
			FILE_ATTRIBUTE_NORMAL,
			nullptr
		);
		if (file == INVALID_HANDLE_VALUE)
		{
			return;
		}
		DWORD written{};
		WriteFile(file, line, static_cast<DWORD>(length), &written, nullptr);
		CloseHandle(file);
	}

	// TEMPORARY DIAGNOSTIC: gate a repeating log line to one per interval, so frame-rate call
	// sites can log without flooding the file. The caller owns the stamp.
	inline bool DiagShouldLog(LONG& stamp, DWORD interval = 1000) noexcept
	{
		const auto now = static_cast<LONG>(GetTickCount());
		const auto previous = stamp;
		if (static_cast<DWORD>(now - previous) < interval)
		{
			return false;
		}
		return InterlockedCompareExchange(&stamp, now, previous) == previous;
	}
}
