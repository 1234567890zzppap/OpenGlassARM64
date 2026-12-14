#include "pch.h"
#include "Shared.hpp"
#include "GlassFrameIntegrity.hpp"
#include "uDwmProjection.hpp"
#include "WindowFrameBounds.hpp"

using namespace OpenGlass;

namespace OpenGlass::GlassFrameIntegrity
{
	bool MyCSecondaryWindowRepresentation_s_CalculateWindowMetrics(const uDWM::CWindowData* data, DWORD usage, bool hasClientWindow, SIZE* size, MARGINS* margins);
	RECT* MyCTopLevelWindow_GetActualWindowRect(uDWM::CTopLevelWindow* This, RECT* rect, char relative, char respectMaximizedClip, bool excludeShadowMargins);
	HRESULT MyCTopLevelWindow_UpdatePinnedParts(uDWM::CTopLevelWindow* This);
	bool MyCSecondaryWindowRepresentation_CalculateWindowMetrics(uDWM::CSecondaryWindowRepresentation* This, SIZE* size, MARGINS* margins);
	void MyCProjectionBorderVisual_UpdateRectFromWindow(uDWM::CProjectionBorderVisual* This, uDWM::CWindowData* data);
	void MyCProjectionBorderVisualShim_UpdateRectFromWindow(uDWM::CProjectionBorderVisualShim* This, uDWM::CWindowData* data);

	Projection::Detour<uDWM::Symbol_CTopLevelWindow_GetActualWindowRect, &MyCTopLevelWindow_GetActualWindowRect> g_CTopLevelWindow_GetActualWindowRect_Org{};
	Projection::Detour<uDWM::Symbol_CTopLevelWindow_UpdatePinnedParts, &MyCTopLevelWindow_UpdatePinnedParts> g_CTopLevelWindow_UpdatePinnedParts_Org{};
	Projection::Detour<uDWM::Symbol_CSecondaryWindowRepresentation_CalculateWindowMetrics, &MyCSecondaryWindowRepresentation_CalculateWindowMetrics> g_CSecondaryWindowRepresentation_CalculateWindowMetrics_Org{};
	Projection::Detour<uDWM::Symbol_CProjectionBorderVisual_UpdateRectFromWindow, &MyCProjectionBorderVisual_UpdateRectFromWindow> g_CProjectionBorderVisual_UpdateRectFromWindow_Org{};
	Projection::Detour<uDWM::Symbol_CProjectionBorderVisualShim_UpdateRectFromWindow, &MyCProjectionBorderVisualShim_UpdateRectFromWindow> g_CProjectionBorderVisualShim_UpdateRectFromWindow_Org{};

	decltype(uDWM::Symbol_CSolidRectangleVisual_UpdateRect.get()) g_CSolidRectangleVisual_UpdateRect{};
	decltype(uDWM::Symbol_CProjectionBorderVisual_UpdateRect.get()) g_CProjectionBorderVisual_UpdateRect{};
	decltype(uDWM::Symbol_CProjectionBorderVisualShim_UpdateRect.get()) g_CProjectionBorderVisualShim_UpdateRect{};
	decltype(uDWM::Symbol_CWindowData_NotifySWROfMarginOrSizeChange.get()) g_CWindowData_NotifySWROfMarginOrSizeChange{};
	Projection::Detour<uDWM::Symbol_CSecondaryWindowRepresentation_s_CalculateWindowMetrics, &MyCSecondaryWindowRepresentation_s_CalculateWindowMetrics> g_CSecondaryWindowRepresentation_s_CalculateWindowMetrics_Org{};
	bool g_useProjectionBorderShim{};

	bool GetAtlasFrameRect(uDWM::CTopLevelWindow* window, RECT* rect, bool relative)
	{
		const auto left = window->GetNCAreaAtlasImage1();
		const auto right = window->GetNCAreaAtlasImage2();
		const auto bottom = window->GetNCAreaAtlasImage3();
		if (!left || !right || !bottom)
		{
			return false;
		}
		// Request native outside margins without entering its modern-border shortcut.
		// This retains its actual maximized-clip flag, not an appearance override.
		g_CTopLevelWindow_GetActualWindowRect_Org(window, rect, relative, true, false);
		auto bounds = window->GetData()->GetWindowRect();
		if (relative)
		{
			OffsetRect(&bounds, -bounds.left, -bounds.top);
		}
		const auto nativeRect = *rect;
		const auto& inside = window->GetFrameInsideMargins();
		*rect = WindowFrameBounds::ExcludeAtlasShadow(
			bounds, *rect, inside,
			left->GetSize(), right->GetSize(), bottom->GetSize()
		);
		// TEMPORARY DIAGNOSTIC: record every input of this rect. The left edge is clamped with
		// max() against the native rect and therefore hides a bad margin or atlas size, while
		// the right edge is clamped with min() and does not - which is why one bad input can
		// leave the right border 1px short of the frame on every window. The outside margins
		// are logged too because their 26100 projection is unverified.
		static LONG s_lastAtlasRectLogTick{};
		if (Shared::DiagShouldLog(s_lastAtlasRectLogTick, 250))
		{
			const auto& outside = window->GetFrameOutsideMargins(false);
			const auto leftSize = left->GetSize();
			const auto rightSize = right->GetSize();
			const auto bottomSize = bottom->GetSize();
			Shared::DiagLog(
				"frame: atlas rect win=%p hwnd=%p rel=%d bounds=(%ld,%ld,%ld,%ld) native=(%ld,%ld,%ld,%ld) inside=(%d,%d,%d,%d) outside=(%d,%d,%d,%d) atlasL=%dx%d atlasR=%dx%d atlasB=%dx%d result=(%ld,%ld,%ld,%ld)",
				window,
				window->GetData()->GetHwnd(),
				relative ? 1 : 0,
				static_cast<long>(bounds.left), static_cast<long>(bounds.top), static_cast<long>(bounds.right), static_cast<long>(bounds.bottom),
				static_cast<long>(nativeRect.left), static_cast<long>(nativeRect.top), static_cast<long>(nativeRect.right), static_cast<long>(nativeRect.bottom),
				static_cast<int>(inside.cxLeftWidth), static_cast<int>(inside.cxRightWidth),
				static_cast<int>(inside.cyTopHeight), static_cast<int>(inside.cyBottomHeight),
				static_cast<int>(outside.cxLeftWidth), static_cast<int>(outside.cxRightWidth),
				static_cast<int>(outside.cyTopHeight), static_cast<int>(outside.cyBottomHeight),
				static_cast<int>(leftSize.cx), static_cast<int>(leftSize.cy),
				static_cast<int>(rightSize.cx), static_cast<int>(rightSize.cy),
				static_cast<int>(bottomSize.cx), static_cast<int>(bottomSize.cy),
				static_cast<long>(rect->left), static_cast<long>(rect->top), static_cast<long>(rect->right), static_cast<long>(rect->bottom)
			);
		}
		return true;
	}

	void UpdateThumbnailMargins(const uDWM::CWindowData* data, MARGINS* margins)
	{
		const auto window = data->GetWindow();
		RECT rect;
		if (window && !window->HasMaximizedClip() && !window->GetCloneFrameMargins() && GetAtlasFrameRect(window, &rect, true))
		{
			const auto& bounds = window->GetData()->GetWindowRect();
			*margins = { rect.left, bounds.right - bounds.left - rect.right,
				rect.top, bounds.bottom - bounds.top - rect.bottom };
		}
	}

	void RefreshWindow(uDWM::CTopLevelWindow* window)
	{
		const auto data = window->GetData();
		// A cloned tree can borrow the live owner's data; never notify that owner here.
		if (!data || data->GetWindow() != window)
		{
			return;
		}
		if (const auto border = data->GetProjectionBorder(); border)
		{
			if (g_useProjectionBorderShim)
			{
				MyCProjectionBorderVisualShim_UpdateRectFromWindow(reinterpret_cast<uDWM::CProjectionBorderVisualShim*>(border), data);
			}
			else
			{
				MyCProjectionBorderVisual_UpdateRectFromWindow(reinterpret_cast<uDWM::CProjectionBorderVisual*>(border), data);
			}
			// This sibling may already have been visited in the current frame.
			LOG_IF_FAILED(border->RenderRecursive());
		}
		if (uDWM::g_versionInfo.build >= os::build_w11_21h2)
		{
			g_CWindowData_NotifySWROfMarginOrSizeChange(data, true, false);
		}
	}

	void ApplyHooks()
	{
		const auto build = uDWM::g_versionInfo.build;
		HookHelper::ApplyInlineHooks(
			std::initializer_list<HookHelper::DetourInfo>
			{
				{ &g_CTopLevelWindow_UpdatePinnedParts_Org },
				{ &g_CProjectionBorderVisual_UpdateRectFromWindow_Org, !g_useProjectionBorderShim },
				{ &g_CProjectionBorderVisualShim_UpdateRectFromWindow_Org, g_useProjectionBorderShim },
				{ &g_CTopLevelWindow_GetActualWindowRect_Org, build >= os::build_w11_21h2 },
				{ &g_CSecondaryWindowRepresentation_s_CalculateWindowMetrics_Org, build >= os::build_w11_21h2 && build < os::build_w11_22h2 },
				{ &g_CSecondaryWindowRepresentation_CalculateWindowMetrics_Org, build >= os::build_w11_22h2 }
			}
		);
	}
}

RECT* GlassFrameIntegrity::MyCTopLevelWindow_GetActualWindowRect(
	uDWM::CTopLevelWindow* This, RECT* rect, char relative, char respectMaximizedClip, bool excludeShadowMargins)
{
	if (respectMaximizedClip && excludeShadowMargins && GetAtlasFrameRect(This, rect, relative != 0))
	{
		return rect;
	}
	if (respectMaximizedClip && excludeShadowMargins)
	{
		// TEMPORARY DIAGNOSTIC: the atlas path declined, so the caller keeps the native rect.
		// Without this line the absence of `frame: atlas rect` would be ambiguous - it could
		// also mean the build has no such logging at all.
		static LONG s_lastAtlasSkipLogTick{};
		if (Shared::DiagShouldLog(s_lastAtlasSkipLogTick, 250))
		{
			const auto left = This->GetNCAreaAtlasImage1();
			const auto right = This->GetNCAreaAtlasImage2();
			const auto bottom = This->GetNCAreaAtlasImage3();
			Shared::DiagLog(
				"frame: atlas rect skipped win=%p atlasL=%p atlasR=%p atlasB=%p",
				This, left, right, bottom
			);
		}
	}
	return g_CTopLevelWindow_GetActualWindowRect_Org(This, rect, relative, respectMaximizedClip, excludeShadowMargins);
}

bool GlassFrameIntegrity::MyCSecondaryWindowRepresentation_CalculateWindowMetrics(
	uDWM::CSecondaryWindowRepresentation* This, SIZE* size, MARGINS* margins)
{
	const auto result = g_CSecondaryWindowRepresentation_CalculateWindowMetrics_Org(This, size, margins);
	// Kinds 1 and 2 share the original window owner. Only change the full-window
	// crop; keep native snapshot dimensions and client/explicit-source metrics.
	if (result && (This->GetKind() == 1 || This->GetKind() == 2) && !(This->GetFlags() & 0x84))
	{
		UpdateThumbnailMargins(This->GetData(), margins);
	}
	return result;
}

bool GlassFrameIntegrity::MyCSecondaryWindowRepresentation_s_CalculateWindowMetrics(
	const uDWM::CWindowData* data, DWORD usage, bool hasClientWindow, SIZE* size, MARGINS* margins)
{
	const auto result = g_CSecondaryWindowRepresentation_s_CalculateWindowMetrics_Org(data, usage, hasClientWindow, size, margins);
	if (result && !(usage & 0x84))
	{
		UpdateThumbnailMargins(data, margins);
	}
	return result;
}

void GlassFrameIntegrity::MyCProjectionBorderVisual_UpdateRectFromWindow(
	uDWM::CProjectionBorderVisual* This, uDWM::CWindowData* data)
{
	g_CProjectionBorderVisual_UpdateRectFromWindow_Org(This, data);
	if (const auto window = data->GetWindow(); window)
	{
		RECT rect;
		window->GetActualWindowRect(&rect, false, true, true);
		// TEMPORARY DIAGNOSTIC: the rect that positions the window border visual. If its right
		// edge is one pixel short of the window rect, the missing right border line is here.
		static LONG s_lastBorderRectLogTick{};
		if (Shared::DiagShouldLog(s_lastBorderRectLogTick, 250))
		{
			const auto& bounds = data->GetWindowRect();
			Shared::DiagLog(
				"frame: border visual win=%p hwnd=%p shim=0 rect=(%ld,%ld,%ld,%ld) bounds=(%ld,%ld,%ld,%ld)",
				window, data->GetHwnd(),
				static_cast<long>(rect.left), static_cast<long>(rect.top), static_cast<long>(rect.right), static_cast<long>(rect.bottom),
				static_cast<long>(bounds.left), static_cast<long>(bounds.top), static_cast<long>(bounds.right), static_cast<long>(bounds.bottom)
			);
		}
		if (uDWM::g_versionInfo.build >= os::build_w11_22h2)
		{
			g_CSolidRectangleVisual_UpdateRect(reinterpret_cast<uDWM::CSolidRectangleVisual*>(This), rect);
		}
		else
		{
			g_CProjectionBorderVisual_UpdateRect(This, rect);
		}
	}
}

void GlassFrameIntegrity::MyCProjectionBorderVisualShim_UpdateRectFromWindow(
	uDWM::CProjectionBorderVisualShim* This, uDWM::CWindowData* data)
{
	// Retain native capture/projection selection, rounded corners and DPI updates.
	g_CProjectionBorderVisualShim_UpdateRectFromWindow_Org(This, data);
	if (const auto window = data->GetWindow(); window)
	{
		RECT rect;
		window->GetActualWindowRect(&rect, false, true, true);
		static LONG s_lastBorderShimRectLogTick{};
		if (Shared::DiagShouldLog(s_lastBorderShimRectLogTick, 250))
		{
			const auto& bounds = data->GetWindowRect();
			Shared::DiagLog(
				"frame: border visual win=%p hwnd=%p shim=1 rect=(%ld,%ld,%ld,%ld) bounds=(%ld,%ld,%ld,%ld)",
				window, data->GetHwnd(),
				static_cast<long>(rect.left), static_cast<long>(rect.top), static_cast<long>(rect.right), static_cast<long>(rect.bottom),
				static_cast<long>(bounds.left), static_cast<long>(bounds.top), static_cast<long>(bounds.right), static_cast<long>(bounds.bottom)
			);
		}
		g_CProjectionBorderVisualShim_UpdateRect(This, rect);
	}
}

HRESULT GlassFrameIntegrity::MyCTopLevelWindow_UpdatePinnedParts(uDWM::CTopLevelWindow* This)
{
	const auto hr = g_CTopLevelWindow_UpdatePinnedParts_Org(This);
	if (SUCCEEDED(hr))
	{
		// UpdateWindowVisuals supplies intrinsic bitmap sizes; UpdatePinnedParts
		// finishes their realized dimensions. Notify only after that layout completes.
		RefreshWindow(This);
	}
	return hr;
}

void GlassFrameIntegrity::Update([[maybe_unused]] GlassEngine::UpdateType type)
{
}

void GlassFrameIntegrity::Startup()
{
	g_useProjectionBorderShim = uDWM::Symbol_CProjectionBorderVisualShim_UpdateRectFromWindow.try_get() != nullptr;
	if (uDWM::g_versionInfo.build >= os::build_w11_22h2)
	{
		g_CSolidRectangleVisual_UpdateRect = uDWM::Symbol_CSolidRectangleVisual_UpdateRect.get();
	}
	else
	{
		g_CProjectionBorderVisual_UpdateRect = uDWM::Symbol_CProjectionBorderVisual_UpdateRect.get();
	}
	if (g_useProjectionBorderShim)
	{
		g_CProjectionBorderVisualShim_UpdateRect = uDWM::Symbol_CProjectionBorderVisualShim_UpdateRect.get();
	}
	if (uDWM::g_versionInfo.build >= os::build_w11_21h2)
	{
		g_CWindowData_NotifySWROfMarginOrSizeChange = uDWM::Symbol_CWindowData_NotifySWROfMarginOrSizeChange.get();
	}
	ApplyHooks();
}

void GlassFrameIntegrity::Shutdown()
{
	ApplyHooks();
}

void GlassFrameIntegrity::Cleanup()
{
}
