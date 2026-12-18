#include "pch.h"
#include "Shared.hpp"
#include "GlassInfra.hpp"
#include "GlassFrameDemodernizer.hpp"
#include "DetourChains.hpp"

using namespace OpenGlass;

namespace OpenGlass::GlassFrameDemodernizer
{
	extern "C" bool WINAPI MySetMargin(
		MARGINS* dstMargins,
		int cxLeftWidth,
		int cxRightWidth,
		int cyTopHeight,
		int cyBottomHeight,
		const MARGINS* srcMargins
	);
	extern "C" bool WINAPI MySetMargin_Impl(
		MARGINS* dstMargins,
		int cxLeftWidth,
		int cxRightWidth,
		int cyTopHeight,
		int cyBottomHeight,
		const MARGINS* srcMargins
	);

	DetourChains::TopLevelWindowValidateVisualDemodernizerNode g_CTopLevelWindow_ValidateVisual_Org{};
	DetourChains::TopLevelWindowUpdateNCAreaBackgroundDemodernizerNode g_CTopLevelWindow_UpdateNCAreaBackground_Org{};
	Projection::CustomDispatchDetour<uDWM::Symbol_SetMargin, &MySetMargin> g_SetMargin_Org{};

#if defined(_M_ARM64)
	const uint32_t* FindFramePredicateCall(std::span<const uint32_t> words, uintptr_t target, bool branchOnTrue)
	{
		const uint32_t* match{};
		for (size_t i = 0; i + 1 < words.size(); ++i)
		{
			const auto call = words[i];
			if ((call >> 26) != 0x25u) // BL imm26
			{
				continue;
			}
			const auto delta = static_cast<int32_t>(call << 6) >> 4;
			if (reinterpret_cast<uintptr_t>(&words[i]) + delta != target)
			{
				continue;
			}
			// 28000.1450 tests bit zero of the bool result with TBZ/TBNZ.
			const auto test = words[i + 1] & 0xFFF8001Fu;
			FAIL_FAST_IF_FAILED_MSG(
				!match && test == (branchOnTrue ? 0x37000000u : 0x36000000u) ? S_OK : E_UNEXPECTED,
				"Unexpected or ambiguous frame predicate call"
			);
			match = &words[i];
		}
		FAIL_FAST_IF_FAILED_MSG(match ? S_OK : E_NOINTERFACE, "Missing frame predicate call");
		return match;
	}
#else
	UCHAR g_callCDesktopManager_IsHighContrastMode_Instructions[]
	{
		// call ???
		0xE8, 0x00, 0x00, 0x00, 0x00,
	};
	// Preserve caller instructions between the call and its test of AL.
	UCHAR g_callCDesktopManager_IsHighContrastMode_replacedInstruction[]
	{
		// mov al, 1
		0xB0, 0x01,
		// nop
		// nop
		// nop
		0x90, 0x90, 0x90,
	};
	UCHAR g_callCTopLevelWindow_IsShadowNCAreaPart_Instructions[]
	{
		// call ???
		0xE8, 0x00, 0x00, 0x00, 0x00,
		// test al, al
		0x84, 0xC0
	};
	UCHAR g_callCTopLevelWindow_IsShadowNCAreaPart_replacedInstructions[]
	{
		// move al, 0x00
		0xB0, 0x00,
		// nop
		// nop
		// nop
		0x90, 0x90, 0x90,
		// test al, al
		0x84, 0xC0
	};
	std::unordered_map<UCHAR*, std::vector<UCHAR>> g_instructionsToReplace{};
	std::unordered_map<UCHAR*, std::vector<UCHAR>> g_instructionsBackup{};
#endif
	std::vector<HookHelper::InstructionPatch> g_instructionPatches{};
	bool g_systemBackdrop{ false };
}

HRESULT GlassFrameDemodernizer::MyCTopLevelWindow_ValidateVisual(uDWM::CTopLevelWindow* This)
{
	auto data = This->GetData();
	if (!data)
	{
		return g_CTopLevelWindow_ValidateVisual_Org(This);
	}

	auto& systemBackdropType = data->GetSystemBackdropType();
	auto& extendedFrameMargins = data->GetExtendedFrameMargins();
	auto& nonclientAttribute = data->GetNonClientAttributeReference();
	auto& borderUpdatesSuppressed = This->GetIsBorderUpdatesSuppressed();
	const auto disableModernFrames = Shared::g_disableModernBorders;
	const auto old_borderUpdatesSuppressed = borderUpdatesSuppressed;
	const auto old_systemBackdropType = systemBackdropType;
	const auto old_extendedFrameMargins = extendedFrameMargins;
	const auto old_nonclientAttribute = nonclientAttribute;

	g_systemBackdrop = old_systemBackdropType >= DWMSBT_MAINWINDOW;
	systemBackdropType = DWMSBT_NONE;
	if (
		g_systemBackdrop &&
		extendedFrameMargins.cyTopHeight <= 1
	)
	{
		// known issue:
		// set cyTopHeight to any non zero value will cause compatibility issue with Outlook (new)
		// Outlook (new) has drawn its own titlebar buttons with native titlebar buttons hidden,
		// this will make the native titlebar buttons visible
		//
		extendedFrameMargins.cyTopHeight = 0x7FFFFFFF;
		extendedFrameMargins.cxLeftWidth = 0x7FFFFFFF;
		extendedFrameMargins.cxRightWidth = 0x7FFFFFFF;
		extendedFrameMargins.cyBottomHeight = 0x7FFFFFFF;
	}
	if (
		g_systemBackdrop &&
		(
			extendedFrameMargins.cyTopHeight == 0x7FFFFFFF ||
			extendedFrameMargins.cxLeftWidth == 0x7FFFFFFF ||
			extendedFrameMargins.cxRightWidth == 0x7FFFFFFF ||
			extendedFrameMargins.cyBottomHeight == 0x7FFFFFFF
		)
	)
	{
		nonclientAttribute |= 8;
	}

	if (disableModernFrames)
	{
		borderUpdatesSuppressed = true;
		if (const auto windowBorder = This->GetWindowBorder(); windowBorder)
		{
			RETURN_IF_FAILED(windowBorder->EnableBorder(false));
		}
	}

	const auto scope = wil::scope_exit([&, old_borderUpdatesSuppressed, old_systemBackdropType, old_extendedFrameMargins, old_nonclientAttribute]
	{
		if (disableModernFrames)
		{
			borderUpdatesSuppressed = old_borderUpdatesSuppressed;
		}
		if (g_systemBackdrop)
		{
			extendedFrameMargins = old_extendedFrameMargins;
			nonclientAttribute = old_nonclientAttribute;
			g_systemBackdrop = false;
		}
		systemBackdropType = old_systemBackdropType;
	});

	return g_CTopLevelWindow_ValidateVisual_Org(This);
}

HRESULT GlassFrameDemodernizer::MyCTopLevelWindow_UpdateNCAreaBackground(uDWM::CTopLevelWindow* This)
{
	auto& highContrastMode = uDWM::CDesktopManager::GetInstance()->GetIsHighContrastMode();
	const auto old_highContrastMode = highContrastMode;

	highContrastMode = true;
	const auto highContrastFakeScope = wil::scope_exit([&highContrastMode, old_highContrastMode]
	{
		highContrastMode = old_highContrastMode;
	});

	return g_CTopLevelWindow_UpdateNCAreaBackground_Org(This);
}

bool WINAPI GlassFrameDemodernizer::MySetMargin_Impl(
	MARGINS* dstMargins,
	int cxLeftWidth,
	int cxRightWidth,
	int cyTopHeight,
	int cyBottomHeight,
	const MARGINS* srcMargins
)
{
	return g_SetMargin_Org.Dispatch(
		[](MARGINS* destination, int left, int right, int top, int bottom, const MARGINS* source)
		{
			return g_SetMargin_Org(
				destination,
				left,
				right,
				Shared::g_disableModernBorders ? std::max(0, top) : top,
				bottom,
				source
			);
		},
		dstMargins,
		cxLeftWidth,
		cxRightWidth,
		cyTopHeight,
		cyBottomHeight,
		srcMargins
	);
}

void GlassFrameDemodernizer::Update(GlassEngine::UpdateType type)
{
	if (uDWM::g_versionInfo.build < os::build_w11_21h2)
	{
		return;
	}

	if (type & GlassEngine::UpdateType::Theme)
	{
		Shared::g_disableModernBorders = static_cast<bool>(GlassEngine::GetDwordFromRegistry(L"DisableModernBorders", FALSE));
	}
}

void GlassFrameDemodernizer::Startup()
{
#if defined(_M_ARM64)
	const auto words = GlassInfra::GetArm64FunctionInstructions(
		reinterpret_cast<const void*>(uDWM::Symbol_CTopLevelWindow_UpdateWindowVisuals.get())
	);
	g_instructionPatches.clear();
	g_instructionPatches.reserve(2);
	const auto prepare = [words](uintptr_t target, bool branchOnTrue, uint32_t replacement)
	{
		const auto site = FindFramePredicateCall(words, target, branchOnTrue);
		const auto original = reinterpret_cast<UCHAR*>(const_cast<uint32_t*>(site));
		const auto bytes = reinterpret_cast<const UCHAR*>(&replacement);
		g_instructionPatches.emplace_back().Prepare(
			original,
			std::vector<UCHAR>(original, original + sizeof(*site)),
			std::vector<UCHAR>(bytes, bytes + sizeof(replacement))
		);
	};
	prepare(reinterpret_cast<uintptr_t>(uDWM::Symbol_CDesktopManager_IsHighContrastMode.get()), false, 0x52800020u); // MOV W0,#1
	prepare(reinterpret_cast<uintptr_t>(uDWM::Symbol_CTopLevelWindow_IsShadowNCAreaPart.get()), true, 0x52800000u); // MOV W0,#0
#else

	auto CTopLevelWindow_UpdateWindowVisuals_Instructions =
		static_cast<UCHAR*>(Util::force_cast_from(uDWM::Symbol_CTopLevelWindow_UpdateWindowVisuals.get()));
	auto CDesktopManager_IsHighContrastMode_Instructions =
		static_cast<UCHAR*>(Util::force_cast_from(uDWM::Symbol_CDesktopManager_IsHighContrastMode.get()));
	auto CTopLevelWindow_IsShadowNCAreaPart_Instructions =
		static_cast<UCHAR*>(Util::force_cast_from(uDWM::Symbol_CTopLevelWindow_IsShadowNCAreaPart.get()));

	auto i = 1'500;
	const auto CTopLevelWindow_UpdateWindowVisuals_Instructions_Previous = CTopLevelWindow_UpdateWindowVisuals_Instructions;
	bool callCDesktopManager_IsHighContrastMode_SecondTime{};
	do
	{
		*reinterpret_cast<DWORD*>(&g_callCDesktopManager_IsHighContrastMode_Instructions[1]) = static_cast<DWORD>(CDesktopManager_IsHighContrastMode_Instructions - (CTopLevelWindow_UpdateWindowVisuals_Instructions + 5));
		if (
			memcmp(
				CTopLevelWindow_UpdateWindowVisuals_Instructions,
				g_callCDesktopManager_IsHighContrastMode_Instructions,
				sizeof(g_callCDesktopManager_IsHighContrastMode_Instructions)
			) == 0
		)
		{
			// in case we touched the inlined call part of CTopLevelWindow::GetBorderRect
			if (callCDesktopManager_IsHighContrastMode_SecondTime)
			{
				g_instructionsBackup.clear();
				g_instructionsToReplace.clear();
			}
			std::vector<UCHAR> backup(sizeof(g_callCDesktopManager_IsHighContrastMode_Instructions), 0);
			memcpy_s(
				backup.data(),
				backup.size(),
				CTopLevelWindow_UpdateWindowVisuals_Instructions,
				sizeof(g_callCDesktopManager_IsHighContrastMode_Instructions)
			);
			g_instructionsBackup.insert_or_assign(
				CTopLevelWindow_UpdateWindowVisuals_Instructions,
				backup
			);
			g_instructionsToReplace.insert_or_assign(
				CTopLevelWindow_UpdateWindowVisuals_Instructions,
				std::vector(std::begin(g_callCDesktopManager_IsHighContrastMode_replacedInstruction), std::end(g_callCDesktopManager_IsHighContrastMode_replacedInstruction))
			);
			callCDesktopManager_IsHighContrastMode_SecondTime = true;
		}

		CTopLevelWindow_UpdateWindowVisuals_Instructions += 1;
		i--;
	} while (i);

	CTopLevelWindow_UpdateWindowVisuals_Instructions = CTopLevelWindow_UpdateWindowVisuals_Instructions_Previous;

	i = 1500;
	do
	{
		*reinterpret_cast<DWORD*>(&g_callCTopLevelWindow_IsShadowNCAreaPart_Instructions[1]) = static_cast<DWORD>(CTopLevelWindow_IsShadowNCAreaPart_Instructions - (CTopLevelWindow_UpdateWindowVisuals_Instructions + 5));
		if (
			memcmp(
				CTopLevelWindow_UpdateWindowVisuals_Instructions,
				g_callCTopLevelWindow_IsShadowNCAreaPart_Instructions,
				sizeof(g_callCTopLevelWindow_IsShadowNCAreaPart_Instructions)
			) == 0
		)
		{
			std::vector<UCHAR> backup(sizeof(g_callCTopLevelWindow_IsShadowNCAreaPart_Instructions), 0);
			memcpy_s(
				backup.data(),
				backup.size(),
				CTopLevelWindow_UpdateWindowVisuals_Instructions,
				sizeof(g_callCTopLevelWindow_IsShadowNCAreaPart_Instructions)
			);
			g_instructionsBackup.insert_or_assign(
				CTopLevelWindow_UpdateWindowVisuals_Instructions,
				backup
			);
			g_instructionsToReplace.insert_or_assign(
				CTopLevelWindow_UpdateWindowVisuals_Instructions,
				std::vector(std::begin(g_callCTopLevelWindow_IsShadowNCAreaPart_replacedInstructions), std::end(g_callCTopLevelWindow_IsShadowNCAreaPart_replacedInstructions))
			);
			break;
		}

		CTopLevelWindow_UpdateWindowVisuals_Instructions += 1;
		i--;
	} while (i);

	FAIL_FAST_IF_FAILED_MSG(g_instructionsToReplace.size() == 2 ? S_OK : E_NOINTERFACE, "Unable to locate the complete frame-demodernizer instruction patch set");
	g_instructionPatches.clear();
	g_instructionPatches.reserve(g_instructionsToReplace.size());
	for (const auto& [address, instructions] : g_instructionsToReplace)
	{
		const auto backup = g_instructionsBackup.find(address);
		FAIL_FAST_IF_FAILED_MSG(backup != g_instructionsBackup.end() ? S_OK : E_UNEXPECTED, "Missing captured instruction bytes at %p", address);
		auto& patch = g_instructionPatches.emplace_back();
		patch.Prepare(
			address,
			backup->second,
			instructions
		);
	}
#endif
	for (auto& patch : g_instructionPatches)
	{
		HookHelper::GetCurrentHookTransaction().Apply(patch);
	}

	HookHelper::ApplyInlineHooks(
		std::initializer_list<HookHelper::DetourInfo>
		{
			{ &g_CTopLevelWindow_ValidateVisual_Org },
			{ &g_CTopLevelWindow_UpdateNCAreaBackground_Org },
			{ &g_SetMargin_Org },
		}
	);
}

void GlassFrameDemodernizer::Shutdown()
{
	HookHelper::ApplyInlineHooks(
		std::initializer_list<HookHelper::DetourInfo>
		{
			{ &g_CTopLevelWindow_ValidateVisual_Org },
			{ &g_CTopLevelWindow_UpdateNCAreaBackground_Org },
			{ &g_SetMargin_Org },
		}
	);

	for (auto& patch : g_instructionPatches)
	{
		HookHelper::GetCurrentHookTransaction().Apply(patch);
	}
}

void GlassFrameDemodernizer::Cleanup()
{
#if !defined(_M_ARM64)
	g_instructionsBackup.clear();
	g_instructionsToReplace.clear();
#endif
	g_instructionPatches.clear();
}
