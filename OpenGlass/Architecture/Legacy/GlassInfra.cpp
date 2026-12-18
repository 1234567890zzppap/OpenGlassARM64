#include "pch.h"
#include "MsstyleInternals.hpp"
#include "GlassInfra.hpp"
#include "uDwmProjection.hpp"
#include "Shared.hpp"
#include "dwmcoreProjection.hpp"
#include "GlassEffectBrush.hpp"
#include "GlassReflectionBrush.hpp"
#include "GlassRenderer.hpp"
#include "GlassIntegrity.hpp"
#include "CaptionTextHandler.hpp"
#include "CustomThemeAtlasLoader.hpp"
#include "BlurSettings.hpp"
#include "SystemSettings.hpp"
#include "DetourChains.hpp"

using namespace OpenGlass;
namespace OpenGlass::GlassInfra
{
	HRGN WINAPI MyCreateRoundRectRgn(int x1, int y1, int x2, int y2, int w, int h);
	HRGN WINAPI MyCreateRectRgn(int x1, int y1, int x2, int y2);
	HRGN WINAPI MyExtCreateRegion(const XFORM* lpx, DWORD nCount, const RGNDATA* lpData);
	HRESULT MyResourceHelper_CreateGeometryFromHRGN(HRGN hrgn, uDWM::CRgnGeometryProxy** geometry);

	HRESULT MyIDCompositionDesktopDevice_WaitForCommitCompletion(IDCompositionDesktopDevice* This);
	HRESULT MyCD2DContext_DestroyDeviceResources(dwmcore::CD2DContext* This);
	HRESULT MyCDesktopManager_ReleaseDXGIAdapter(uDWM::CDesktopManager* This);
	HRESULT MyCGraphicsDeviceManager_ReleaseGraphicsDevice(PVOID This);
	HRESULT MyCTopLevelWindow_EnsureImages_Pre_W10_1903(uDWM::IDwmChannel* channel);
	HRESULT MyCTopLevelWindow_EnsureImages_At_Least_W10_1903();

	decltype(&MyCreateRoundRectRgn) g_CreateRoundRectRgn_Org{ nullptr };
	decltype(&MyCreateRectRgn) g_CreateRectRgn_Org{ nullptr };
	decltype(&MyExtCreateRegion) g_ExtCreateRegion_Org{ nullptr };
	HookHelper::ImportHook g_gdiImportHooks;

	decltype(&MyIDCompositionDesktopDevice_WaitForCommitCompletion) g_IDCompositionDesktopDevice_WaitForCommitCompletion_Org{ nullptr };
	decltype(&MyIDCompositionDesktopDevice_WaitForCommitCompletion)* g_IDCompositionDesktopDevice_WaitForCommitCompletion_Org_Address{ nullptr };
	HookHelper::PointerHook<&MyIDCompositionDesktopDevice_WaitForCommitCompletion> g_IDCompositionDesktopDevice_WaitForCommitCompletion_Hook;
	// Rounded frame collection is required even when GlassFrameHandler is disabled.
	Projection::Detour<uDWM::Symbol_ResourceHelper_CreateGeometryFromHRGN, &MyResourceHelper_CreateGeometryFromHRGN> g_ResourceHelper_CreateGeometryFromHRGN_Org{};
	DetourChains::TopLevelWindowUpdateNCAreaBackgroundInfraNode g_CTopLevelWindow_UpdateNCAreaBackground_Org{};
	Projection::Detour<dwmcore::Symbol_CD2DContext_DestroyDeviceResources, &MyCD2DContext_DestroyDeviceResources> g_CD2DContext_DestroyDeviceResources_Org{};
	Projection::Detour<uDWM::Symbol_CDesktopManager_ReleaseDXGIAdapter, &MyCDesktopManager_ReleaseDXGIAdapter> g_CDesktopManager_ReleaseDXGIAdapter_Org{};
	Projection::Detour<uDWM::Symbol_CGraphicsDeviceManager_ReleaseGraphicsDevice, &MyCGraphicsDeviceManager_ReleaseGraphicsDevice> g_CGraphicsDeviceManager_ReleaseGraphicsDevice_Org{};
	Projection::Detour<uDWM::Symbol_CTopLevelWindow_EnsureImages_Pre_18362, &MyCTopLevelWindow_EnsureImages_Pre_W10_1903> g_CTopLevelWindow_EnsureImages_Pre_W10_1903_Org{};
	Projection::Detour<uDWM::Symbol_CTopLevelWindow_EnsureImages_18362, &MyCTopLevelWindow_EnsureImages_At_Least_W10_1903> g_CTopLevelWindow_EnsureImages_At_Least_W10_1903_Org{};

	UINT g_drawGeometryCommandType{};

	void RedrawTopLevelWindow(uDWM::CTopLevelWindow* window, bool deepRedraw, bool notifySizeChange)
	{
		if (uDWM::g_versionInfo.build >= os::build_w11_22h2)
		{
			if (const auto dwriteTextVisual = window->GetDWriteTextVisual(); dwriteTextVisual)
			{
				// update text offset
				dwriteTextVisual->SetDirtyFlags(8);
				// update text color
				dwriteTextVisual->SetDirtyFlags(0x1000);
			}
		}
		else
		{
			// update text
			window->SetDirtyFlags(0x10000u);
		}
		if (deepRedraw)
		{
			// clear extra reflection draw geometry command
			if (const auto legacyVisual = window->GetLegacyVisual(); legacyVisual)
			{
				legacyVisual->ClearInstructions();
			}
		}
		// update accent
		window->OnAccentPolicyUpdated();
		// update nc background
		window->SetDirtyFlags(0x100000u);
		// update window visuals
		window->SetDirtyFlags(0x1000000u);
		// update blur behind
		window->OnBlurBehindUpdated();
		// update system backdrop
		if (uDWM::g_versionInfo.build >= os::build_w11_21h2)
		{
			window->SetDirtyFlags(0x4000u);
		}
		// Only the final unload redraw restores native recording/thumbnail bounds.
		if (notifySizeChange)
		{
			const auto data = window->GetData();
			LOG_IF_FAILED(data->OnWindowSizeUpdated());
			if (const auto border = data->GetProjectionBorder(); border)
			{
				LOG_IF_FAILED(border->RenderRecursive());
			}
		}
	}

	void ApplyCornerRadiusToWindowFrames(int radius)
	{
		if (uDWM::g_versionInfo.build >= os::build_w11_24h2)
		{
			return;
		}
		if (radius == -1)
		{
			return;
		}

		for (int i = 0; i < 6; i++)
		{
			// tool window frames should always have square corners
			if (i == 4 || i == 5)
			{
				uDWM::CTopLevelWindow::GetWindowFrames()[i]->GetCornerRadius() = 0;
			}
			else
			{
				uDWM::CTopLevelWindow::GetWindowFrames()[i]->GetCornerRadius() = radius;
			}
		}
	}
}

namespace OpenGlass::uDWM
{
#if defined(_M_ARM64)
	// ARM64 uDWM keeps CWindowList::GetWindowListForDesktop only as inlined copies before
	// 24H2, so the projection leaves the Symbol unresolved there and publishes this
	// desktop-map reconstruction instead. From 24H2 on the native function exists and the
	// projection resolves it, which keeps ARM64 on the same lookup path as x64.
	PRLIST_ENTRY Fallback_CWindowList_GetWindowListForDesktop(CWindowList* windowList, ULONG_PTR desktopID)
	{
		if (g_versionInfo.build < os::build_w11_21h2) [[unlikely]]
		{
			// The desktop-window-list map Layout is only verified from Windows 11 on
			// ARM64, so older ARM64 builds stay unsupported instead of guessed.
			return nullptr;
		}
		const auto findElement = Symbol_CWindowList_DesktopWindowListMap_FindElement.get();
		const auto entry = findElement(
			CWindowList_DesktopWindowListMap.address(windowList),
			desktopID
		);
		return entry ? CWindowList_DESKTOP_WINDOWLIST_MAP_ENTRY_RList.address(entry) : nullptr;
	}
#endif
}

bool GlassInfra::IsDrawGeometryCommand(UINT commandType, const DWM::span<const BYTE>* resources) noexcept
{
	return
		commandType == g_drawGeometryCommandType &&
		resources->length == sizeof(dwmcore::CDrawGeometryCommand);
}

HRESULT GlassInfra::MyResourceHelper_CreateGeometryFromHRGN(HRGN hrgn, uDWM::CRgnGeometryProxy** geometry)
{
	if (g_combinedRgn)
	{
		CombineRgn(
			g_combinedRgn.get(),
			g_combinedRgn.get(),
			hrgn,
			RGN_OR
		);
	}

	return g_ResourceHelper_CreateGeometryFromHRGN_Org(
		hrgn,
		geometry
	);
}

HRESULT GlassInfra::MyCTopLevelWindow_UpdateNCAreaBackground(uDWM::CTopLevelWindow* This)
{
	// Capture the region for this call only. Both captures used to be file-scope globals, so a
	// second window entering this function (or a nested call) released the very region the
	// first one was still combining into; DWM then combined into a freed HRGN and died with
	// STATUS_FATAL_MEMORY_EXHAUSTION from the GDI allocator. Save whatever the outer call had
	// captured and put it back when this call returns.
	auto previousRgn = std::move(g_combinedRgn);
	const auto previousRedirect = g_redirectFirstCreateRectRgnCall;

	g_redirectFirstCreateRectRgnCall = true;
	g_combinedRgn.reset(CreateRectRgn(0, 0, 0, 0));
	const auto combinedRgnScope = wil::scope_exit([&]
	{
		g_redirectFirstCreateRectRgnCall = std::nullopt;
		g_combinedRgn.reset();
		g_combinedRgn = std::move(previousRgn);
		g_redirectFirstCreateRectRgnCall = previousRedirect;
	});
	const auto diagResult = g_CTopLevelWindow_UpdateNCAreaBackground_Org(This);
	// TEMPORARY DIAGNOSTIC: rate-limited frame-geometry sample, so the ARM64 24H2 glass and
	// window-size defects can be read from data instead of inferred.
	static LONG s_lastGeometryLogTick{};
	if (Shared::DiagShouldLog(s_lastGeometryLogTick))
	{
		RECT box{};
		if (g_combinedRgn)
		{
			GetRgnBox(g_combinedRgn.get(), &box);
		}
		Shared::DiagLog(
			"region: UpdateNCABg win=%p hr=%08X empty=%d combined=(%ld,%ld,%ld,%ld) rounded=(%ld,%ld,%ld,%ld) diameter=%d",
			This,
			static_cast<unsigned>(diagResult),
			IsRectEmpty(&box) ? 1 : 0,
			static_cast<long>(box.left), static_cast<long>(box.top), static_cast<long>(box.right), static_cast<long>(box.bottom),
			static_cast<long>(g_roundedBounds.left), static_cast<long>(g_roundedBounds.top), static_cast<long>(g_roundedBounds.right), static_cast<long>(g_roundedBounds.bottom),
			g_diameter
		);
	}
	return diagResult;
}

HRGN WINAPI GlassInfra::MyCreateRoundRectRgn(int x1, int y1, int x2, int y2, int w, int h)
{
	if (Shared::g_roundRectRadius == -1)
	{
		return g_CreateRoundRectRgn_Org(x1, y1, x2, y2, w, h);
	}

	g_diameter = w;
	g_roundedBounds = { x1, y1, x2, y2 };

	if (uDWM::g_versionInfo.build >= os::build_w11_24h2)
	{
		g_diameter = g_window && g_window->IsToolWindow() ? 0 : Shared::g_roundRectRadius * 2;
#if defined(_M_ARM64)
		// 26100 ARM64 UpdateNCAreaBackground requires a rectangular HRGN here.
		// Keep the same bounds and diameter for MyExtCreateRegion's caption clip.
		return g_CreateRectRgn_Org(x1, y1, x2, y2);
#else
		// windows 11 25h2 gdi bug mitigation
		if (g_diameter)
		{
			return g_CreateRoundRectRgn_Org(x1, y1, x2, y2, g_diameter, g_diameter);
		}
		else
		{
			return g_CreateRectRgn_Org(x1, y1, x2, y2);
		}
#endif
	}
	return g_CreateRoundRectRgn_Org(x1, y1, x2, y2, w, h);
}
HRGN WINAPI GlassInfra::MyCreateRectRgn(int x1, int y1, int x2, int y2)
{
	if (Shared::g_roundRectRadius == -1 || (x1 == 0 && y1 == 0 && x2 == 0 && y2 == 0))
	{
		return g_CreateRectRgn_Org(x1, y1, x2, y2);
	}

	if (g_redirectFirstCreateRectRgnCall)
	{
		if (g_redirectFirstCreateRectRgnCall.value() == true)
		{
			g_redirectFirstCreateRectRgnCall = false;
			return MyCreateRoundRectRgn(x1, y1, x2, y2, 0, 0);
		}
	}
	else
	{
		return MyCreateRoundRectRgn(x1, y1, x2, y2, 0, 0);
	}

	return g_CreateRectRgn_Org(x1, y1, x2, y2);
}

HRGN WINAPI GlassInfra::MyExtCreateRegion(const XFORM* lpx, DWORD nCount, const RGNDATA* lpData)
{
	const auto rectangles = reinterpret_cast<LPRECT>(const_cast<RGNDATA*>(lpData)->Buffer);
	// A single caption rectangle can be asymmetric. Its left coordinate is not a right inset.
	if (lpData->rdh.nCount == 4)
	{
		// impl for glass8 .layout propertie DontDeflateInactiveFrameGeometry
		const auto dpi = static_cast<LONG>(uDWM::CDesktopManager::GetInstance()->GetDPIValue());
		if (
			Shared::g_dontDeflateInactiveFrameGeometry &&
			rectangles[0].top == dpi
		)
		{
			// top
			rectangles[0].top -= dpi;
			rectangles[0].left -= dpi;
			rectangles[0].right += dpi;
			// left
			rectangles[1].left -= dpi;
			// right
			rectangles[2].right += dpi;
			// bottom
			rectangles[3].bottom += dpi;
			rectangles[3].left -= dpi;
			rectangles[3].right += dpi;
		}
	}

	// glass8: KNOWN WIN10 LIMITATION: 
	//     - due to the way how Win10 composes windows frames, 
	//       it is not possible to fully apply corner radius
	// but i fixed it
	//
	// g_roundedBounds could be empty if window is maximized
	if (lpData->rdh.nCount == 1 && g_diameter && !IsRectEmpty(&g_roundedBounds))
	{
		const auto roundedRgnScope = wil::scope_exit([] { g_diameter = 0; g_roundedBounds = {}; });
		const HRGN captionRgn = g_ExtCreateRegion_Org(lpx, nCount, lpData);
		if (!captionRgn)
		{
			return captionRgn;
		}
		const wil::unique_hrgn roundedRgn{ g_CreateRoundRectRgn_Org(g_roundedBounds.left, g_roundedBounds.top, g_roundedBounds.right, g_roundedBounds.bottom, g_diameter, g_diameter) };
		if (!roundedRgn)
		{
			return captionRgn;
		}
		CombineRgn(captionRgn, captionRgn, roundedRgn.get(), RGN_AND);
		// TEMPORARY DIAGNOSTIC: proves the substitution ran and records the capture it used,
		// so "no glass at all" can be told apart from "glass with a wrong right edge".
		static LONG s_lastExtCreateRegionLogTick{};
		if (Shared::DiagShouldLog(s_lastExtCreateRegionLogTick, 250))
		{
			Shared::DiagLog(
				"region: ExtCreateRegion rounded=(%ld,%ld,%ld,%ld) diameter=%d win=%p",
				static_cast<long>(g_roundedBounds.left), static_cast<long>(g_roundedBounds.top),
				static_cast<long>(g_roundedBounds.right), static_cast<long>(g_roundedBounds.bottom),
				g_diameter,
				g_window
			);
		}

		return captionRgn;
	}
	return g_ExtCreateRegion_Org(lpx, nCount, lpData);
}

HRESULT GlassInfra::MyIDCompositionDesktopDevice_WaitForCommitCompletion([[maybe_unused]] IDCompositionDesktopDevice* This)
{
	return S_OK;
}

HRESULT GlassInfra::MyCD2DContext_DestroyDeviceResources(dwmcore::CD2DContext* This)
{
	GlassRenderer::DestroyDeviceResources(This);
	GlassIntegrity::DestroyDeviceResources(This);
	return g_CD2DContext_DestroyDeviceResources_Org(This);
}

HRESULT GlassInfra::MyCDesktopManager_ReleaseDXGIAdapter(uDWM::CDesktopManager* This)
{
	CaptionTextHandler::DestroyDeviceResources();
	return g_CDesktopManager_ReleaseDXGIAdapter_Org(This);
}

HRESULT GlassInfra::MyCGraphicsDeviceManager_ReleaseGraphicsDevice(PVOID This)
{
	CaptionTextHandler::DestroyDeviceResources();
	return g_CGraphicsDeviceManager_ReleaseGraphicsDevice_Org(This);
}

HRESULT GlassInfra::MyCTopLevelWindow_EnsureImages_Pre_W10_1903(uDWM::IDwmChannel* channel)
{
	const auto result = g_CTopLevelWindow_EnsureImages_Pre_W10_1903_Org(channel);
	ApplyCornerRadiusToWindowFrames(Shared::g_roundRectRadius);
	return result;
}
HRESULT GlassInfra::MyCTopLevelWindow_EnsureImages_At_Least_W10_1903()
{
	const auto result = g_CTopLevelWindow_EnsureImages_At_Least_W10_1903_Org();
	ApplyCornerRadiusToWindowFrames(Shared::g_roundRectRadius);
	return result;
}

void GlassInfra::Update(GlassEngine::UpdateType type)
{
	if (type & GlassEngine::UpdateType::Theme)
	{
		Shared::g_textGlowMode = GlassEngine::GetDwordFromRegistry(L"TextGlowMode", 1);

		WCHAR reflectionTexturePath[MAX_PATH]{};
		GlassEngine::GetStringFromRegistry(L"CustomThemeReflection", reflectionTexturePath);
		PathUnquoteSpacesW(reflectionTexturePath);
		Shared::g_reflectionTexturePath.assign(reflectionTexturePath);
	}
	if (type & (GlassEngine::UpdateType::Framework | GlassEngine::UpdateType::Backdrop))
	{
		Shared::g_disableOnBattery = static_cast<bool>(
			GlassEngine::GetDwordFromRegistry(
				L"DisableGlassOnBattery",
				1
			)
		);
		Shared::g_energySaverActive = Util::IsEnergySaverEnabled();
	}
	if (type & GlassEngine::UpdateType::Backdrop)
	{
		Shared::g_uxMitigationFlags = GlassEngine::GetDwordFromRegistry(L"EnableUxMitigation", UxMitigation::DefaultFlags);

		Shared::g_type = static_cast<Shared::GlassType>(std::clamp(GlassEngine::GetDwordFromRegistry(L"GlassType", 0), 0ul, 1ul));
		Shared::g_transparencyEnabled = GlassEngine::GetPersonalizeKey() ? Util::IsTransparencyEnabled(GlassEngine::GetPersonalizeKey()) : true;

		DWORD value = 0;
		Shared::g_reflectionIntensity = std::clamp(static_cast<float>(GlassEngine::GetDwordFromRegistry(L"ColorizationGlassReflectionIntensity")) / 100.f, 0.f, 1.f);

		Shared::g_reflectionParallaxIntensity = std::clamp(static_cast<float>(GlassEngine::GetDwordFromRegistry(L"ColorizationGlassReflectionParallaxIntensity", 13)) / 100.f, 0.f, 1.f);
		Shared::g_reflectionPolicy = static_cast<Shared::ReflectionPolicy>(GlassEngine::GetDwordFromRegistry(L"ColorizationGlassReflectionPolicy", 0xFFFFFFFF));
		Shared::g_blurAmount = BlurSettings::DecodeBlurAmount(GlassEngine::GetDwordFromRegistry(L"BlurDeviation", BlurSettings::DefaultEncodedDeviation));
		Shared::g_blurOptimization = static_cast<D2D1_GAUSSIANBLUR_OPTIMIZATION>(std::clamp(GlassEngine::GetDwordFromRegistry(L"BlurOptimization", 0), 0ul, 2ul));
		Shared::g_roundRectRadius = static_cast<int>(GlassEngine::GetDwordFromRegistry(L"RoundRectRadius"));
		ApplyCornerRadiusToWindowFrames(Shared::g_roundRectRadius);
		
		value = GlassEngine::GetOverridableDwordFromRegistry(L"ColorizationColor", L"ColorizationColorOverride", 0xFFFFFFFF);
		Shared::g_color = Color::FromArgb(value);
		Shared::g_colorInactive = Color::FromArgb(GlassEngine::GetDwordFromRegistry(L"ColorizationColorInactive", value));

		value = GlassEngine::GetDwordFromRegistry(L"ColorizationOpaqueBlendPriority", 0xFFFFFFFF);
		Shared::g_opaqueBlend = static_cast<int>(GlassEngine::GetDwordFromRegistry(L"ColorizationOpaqueBlend"));
		if (value == 0xFFFFFFFF)
		{
			if (Shared::g_type == Shared::GlassType::Blur)
			{
				value = 0;
			}
			else if (Shared::g_type == Shared::GlassType::Aero)
			{
				value = 1;
			}
		}
		Shared::g_opaqueBlendPriority = static_cast<Shared::OpaqueBlendPriority>(std::clamp(value, 0ul, 1ul));

		Shared::g_useD3DRendering = static_cast<bool>(GlassEngine::GetDwordFromRegistry(L"UseDirect3DRendering", 0));
		// TEMPORARY DIAGNOSTIC: one line per settings epoch. The user hive handles decide whether
		// these values came from HKCU or from the machine key plus built-in defaults, so both the
		// source and the resolved values are recorded together.
		Shared::DiagLog(
			"settings: userKey=%d personalizeKey=%d type=%u opaqueBlend=%d transparency=%d transparencyDisabled=%d blur=%.2f radius=%d color=%08X colorInactive=%08X forcedCalls=%08X energySaver=%d onBattery=%d",
			GlassEngine::GetDwmKey() ? 1 : 0,
			GlassEngine::GetPersonalizeKey() ? 1 : 0,
			static_cast<unsigned>(Shared::g_type),
			Shared::g_opaqueBlend ? 1 : 0,
			Shared::g_transparencyEnabled ? 1 : 0,
			Shared::IsTransparencyDisabled() ? 1 : 0,
			static_cast<double>(Shared::g_blurAmount),
			Shared::g_roundRectRadius,
			Color::ToArgb(Shared::g_color),
			Color::ToArgb(Shared::g_colorInactive),
			GlassEngine::GetDwordFromRegistry(L"DemodernizerForcedCalls"),
			Shared::g_energySaverActive ? 1 : 0,
			Shared::g_disableOnBattery ? 1 : 0
		);
	}
}

#if defined(_M_ARM64)
std::span<const std::uint32_t> GlassInfra::GetArm64FunctionInstructions(const BYTE* symbol) noexcept
{
	// The PDB supplies the entry. ARM64 .pdata (packed) or .xdata (full)
	// supplies the extent in instructions, excluding adjacent functions.
	const auto entry = reinterpret_cast<DWORD64>(symbol);
	DWORD64 imageBase{};
	const auto function = RtlLookupFunctionEntry(entry, &imageBase, nullptr);
	if (!function || imageBase + function->BeginAddress != entry)
	{
		return {};
	}
	const size_t count = function->Flag ? function->FunctionLength :
		reinterpret_cast<const IMAGE_ARM64_RUNTIME_FUNCTION_ENTRY_XDATA*>(imageBase + function->UnwindData)->FunctionLength;
	return { reinterpret_cast<const std::uint32_t*>(symbol), count };
}
#endif

void GlassInfra::Startup()
{
#if !defined(_M_ARM64)
	if (!g_drawGeometryCommandType)
	{
		switch (dwmcore::g_versionInfo.build)
		{
		case os::build_w10_1809:
		{
			g_drawGeometryCommandType = 460;
			break;
		}
		case os::build_w10_1903:
		{
			g_drawGeometryCommandType = 535;
			break;
		}
		case os::build_w10_2004:
		{
			g_drawGeometryCommandType = 461;
			break;
		}
		case os::build_w11_21h2:
		{
			g_drawGeometryCommandType = 456;
			break;
		}
		case os::build_w11_22h2:
		{
			g_drawGeometryCommandType = 444;
			break;
		}
		// Microsoft has been changing things so frequently since 24H2 that
		// the command types can be completely different under the same build number,
		// they are absolutely insane
		case os::build_w11_24h2:
		{
			break;
		}
		default:
			break;
		}
	}
#endif
#if defined(_M_ARM64)
	if (!g_drawGeometryCommandType)
	{
		// Use the symbol's unwind extent: the successful write can follow an
		// early error return. A command starts with the size, then type and brush.
		const auto instructions = GetArm64FunctionInstructions(
			static_cast<const BYTE*>(dwmcore::Symbol_CRenderDataBuilder_DrawGeometry.get())
		);
		UINT commandType{};
		for (size_t index = 0; index < instructions.size(); ++index)
		{
			// STP wType,wBrush,[xCommand,#sizeof(UINT)]
			const auto store = instructions[index];
			if ((store & 0xFFFF8000u) != 0x29008000u || (store & 31u) == 31u)
			{
				continue;
			}
			// Only step over non-writeback STRs to the same command. Neither
			// the number of intervening stores nor the registers are fixed.
			for (size_t cursor = index; cursor;)
			{
				const auto word = instructions[--cursor];
				if ((word & 0xBFC00000u) == 0xB9000000u && (word & 0x3E0u) == (store & 0x3E0u))
				{
					continue;
				}
				// MOVZ wType,#imm16 (unshifted)
				if ((word & 0xFFE0001Fu) == (0x52800000u | (store & 31u)))
				{
					FAIL_FAST_IF_FAILED_MSG(!commandType ? S_OK : E_UNEXPECTED, "Ambiguous DrawGeometry command type");
					commandType = (word >> 5) & 0xFFFFu;
				}
				break;
			}
		}
		g_drawGeometryCommandType = commandType;
	}
#else
	if (!g_drawGeometryCommandType)
	{
		auto CRenderDataBuilder_DrawGeometry_Instructions = static_cast<UCHAR*>(
			dwmcore::Symbol_CRenderDataBuilder_DrawGeometry.get()
		);

		UCHAR g_movDrawGeometryCommandType_Instructions[]
		{
			// mov dword ptr [rdx+rcx+4], ???
			0xC7, 0x44, 0x0A, 0x04, // 0x00, 0x00, 0x00, 0x00
		};
		auto i = 128;
		do
		{
			if (
				memcmp(
					CRenderDataBuilder_DrawGeometry_Instructions,
					g_movDrawGeometryCommandType_Instructions,
					sizeof(g_movDrawGeometryCommandType_Instructions)
				) == 0
			)
			{
				g_drawGeometryCommandType = *reinterpret_cast<UINT*>(CRenderDataBuilder_DrawGeometry_Instructions + sizeof(g_movDrawGeometryCommandType_Instructions));
				break;
			}

			CRenderDataBuilder_DrawGeometry_Instructions += 1;
			i--;
		} while (i);
	}
#endif

	winrt::com_ptr<IDCompositionDesktopDevice> dcompDevice{ nullptr };
	FAIL_FAST_IF_FAILED_MSG(uDWM::CDesktopManager::GetInstance()->GetInteropCompositorDCompDevicePartner()->QueryInterface(dcompDevice.put()), "Unable to obtain IDCompositionDesktopDevice");
	g_IDCompositionDesktopDevice_WaitForCommitCompletion_Org_Address = reinterpret_cast<decltype(g_IDCompositionDesktopDevice_WaitForCommitCompletion_Org_Address)>(&(HookHelper::get_vftable_from(dcompDevice.get())[4]));
	g_IDCompositionDesktopDevice_WaitForCommitCompletion_Hook.Prepare(
		g_IDCompositionDesktopDevice_WaitForCommitCompletion_Org_Address,
		&g_IDCompositionDesktopDevice_WaitForCommitCompletion_Org
	);
	HookHelper::GetCurrentHookTransaction().Apply(g_IDCompositionDesktopDevice_WaitForCommitCompletion_Hook);

	const auto build_before_w11_24h2 = uDWM::g_versionInfo.build < os::build_w11_24h2;
	const auto build_before_server_2022 = uDWM::g_versionInfo.build < os::build_server_2022;
	g_CreateRoundRectRgn_Org = CreateRoundRectRgn;
	FAIL_FAST_IF_FAILED(g_gdiImportHooks.Prepare(
		uDWM::g_moduleHandle,
		std::initializer_list<HookHelper::ImportDllDetourInfo>
		{
			{
				"gdi32.dll",
				std::initializer_list<HookHelper::ImportFunctionDetourInfo>
				{
					HookHelper::MakeImportDetour<&MyCreateRoundRectRgn>("CreateRoundRectRgn", &g_CreateRoundRectRgn_Org, build_before_w11_24h2),
					HookHelper::MakeImportDetour<&MyCreateRectRgn>("CreateRectRgn", &g_CreateRectRgn_Org, !build_before_w11_24h2),
					HookHelper::MakeImportDetour<&MyExtCreateRegion>("ExtCreateRegion", &g_ExtCreateRegion_Org)
				}
			}
		}
	));
	HookHelper::GetCurrentHookTransaction().Apply(g_gdiImportHooks);

	const auto build_before_w10_1903 = uDWM::g_versionInfo.build < os::build_w10_1903;
	HookHelper::ApplyInlineHooks(
		std::initializer_list<HookHelper::DetourInfo>
		{
			{ &g_CTopLevelWindow_UpdateNCAreaBackground_Org },
			{ &g_ResourceHelper_CreateGeometryFromHRGN_Org },
			{ &g_CD2DContext_DestroyDeviceResources_Org },
			{ &g_CDesktopManager_ReleaseDXGIAdapter_Org, build_before_server_2022 },
			{ &g_CGraphicsDeviceManager_ReleaseGraphicsDevice_Org, !build_before_server_2022 },
			{ &g_CTopLevelWindow_EnsureImages_Pre_W10_1903_Org, build_before_w10_1903 },
			{ &g_CTopLevelWindow_EnsureImages_At_Least_W10_1903_Org, build_before_w11_24h2 && !build_before_w10_1903 }
		}
	);
}

void GlassInfra::Shutdown()
{
	const auto build_before_w10_1903 = uDWM::g_versionInfo.build < os::build_w10_1903;
	const auto build_before_w11_24h2 = uDWM::g_versionInfo.build < os::build_w11_24h2;
	const auto build_before_server_2022 = uDWM::g_versionInfo.build < os::build_server_2022;
	HookHelper::ApplyInlineHooks(
		std::initializer_list<HookHelper::DetourInfo>
		{
			{ &g_CTopLevelWindow_UpdateNCAreaBackground_Org },
			{ &g_ResourceHelper_CreateGeometryFromHRGN_Org },
			{ &g_CD2DContext_DestroyDeviceResources_Org },
			{ &g_CDesktopManager_ReleaseDXGIAdapter_Org, build_before_server_2022 },
			{ &g_CGraphicsDeviceManager_ReleaseGraphicsDevice_Org, !build_before_server_2022 },
			{ &g_CTopLevelWindow_EnsureImages_Pre_W10_1903_Org, build_before_w10_1903 },
			{ &g_CTopLevelWindow_EnsureImages_At_Least_W10_1903_Org, build_before_w11_24h2 && !build_before_w10_1903 }
		}
	);

	HookHelper::GetCurrentHookTransaction().Apply(g_gdiImportHooks);

	HookHelper::GetCurrentHookTransaction().Apply(g_IDCompositionDesktopDevice_WaitForCommitCompletion_Hook);
	
}

void GlassInfra::Cleanup()
{
	g_combinedRgn.reset();
	ApplyCornerRadiusToWindowFrames(0);
	GlassReflectionBrush::RemoveAll();
	GlassEffectBrush::RemoveAll();
}
