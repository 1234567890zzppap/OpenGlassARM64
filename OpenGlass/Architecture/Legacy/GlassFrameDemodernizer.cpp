#include "pch.h"
#include "Shared.hpp"
#include "GlassFrameDemodernizer.hpp"
#include "GlassInfra.hpp"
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

	UCHAR g_callCDesktopManager_IsHighContrastMode_Instructions[]
	{
		// call ???
		0xE8, 0x00, 0x00, 0x00, 0x00,
	};
	// Replace only the call. The caller can schedule other instructions before
	// testing AL, as UpdateWindowVisuals does on 26100.9818.
	UCHAR g_callCDesktopManager_IsHighContrastMode_replacedInstruction[]
	{
		// move al, 0x01
		0xB0, 0x01,
		// nop
		// nop
		// nop
		0x90, 0x90, 0x90,
	};
	UCHAR g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_Instructions[]
	{
		// lea eax, [???-12h]
		0x8D, 0x00, 0xEE,
		// cmp eax, 3
		0x83, 0xF8, 0x03,
		// ja short loc_xxxxxxxx
		0x77,
	};
	UCHAR g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_replacedInstructions[]
	{
		// lea eax, [???-12h]
		0x8D, 0x00, 0xEE,
		// nop
		// nop
		// nop
		0x90, 0x90, 0x90,
		// jmp
		0xEB,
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
	std::vector<HookHelper::InstructionPatch> g_instructionPatches{};
	std::vector<std::byte> g_atlasedImageNullSentinel{};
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

	// Nested validation must restore the margins of its own window.
	const bool systemBackdrop =
		(uDWM::g_versionInfo.build == os::build_w11_21h2 && old_systemBackdropType) ||
		(uDWM::g_versionInfo.build > os::build_w11_21h2 && old_systemBackdropType >= DWMSBT_MAINWINDOW);
	const auto scope = wil::scope_exit([&]
	{
		if (disableModernFrames)
		{
			borderUpdatesSuppressed = old_borderUpdatesSuppressed;
		}
		if (systemBackdrop)
		{
			extendedFrameMargins = old_extendedFrameMargins;
			nonclientAttribute = old_nonclientAttribute;
		}
		systemBackdropType = old_systemBackdropType;
	});

	systemBackdropType = (uDWM::g_versionInfo.build == os::build_w11_21h2 ? DWMSBT_AUTO : DWMSBT_NONE);
	if (
		systemBackdrop &&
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
		systemBackdrop &&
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

	const auto passed_extendedFrameMargins = extendedFrameMargins;
	const auto passed_nonclientAttribute = nonclientAttribute;
	const auto result = g_CTopLevelWindow_ValidateVisual_Org(This);

	// TEMPORARY DIAGNOSTIC: the extended-client-area windows are the ones that come out too
	// long, and the margins are the only input that can inflate the non-client area. Log what
	// the window arrived with, what it was handed to native with, and what native left behind,
	// so the inflation can be attributed to a value instead of a screenshot.
	static LONG s_lastMarginLogTick{};
	if (Shared::DiagShouldLog(s_lastMarginLogTick, 250))
	{
		const auto& windowRect = data->GetWindowRect();
		Shared::DiagLog(
			"margins: win=%p hwnd=%p hr=%08X type=%d->%d backdrop=%d disableModern=%d entry=(%d,%d,%d,%d) passed=(%d,%d,%d,%d) after=(%d,%d,%d,%d) ncAttr=%02X/%02X/%02X rect=(%ld,%ld,%ld,%ld) thickness=%u",
			This,
			data->GetHwnd(),
			static_cast<unsigned>(result),
			static_cast<int>(old_systemBackdropType),
			static_cast<int>(systemBackdropType),
			systemBackdrop ? 1 : 0,
			disableModernFrames ? 1 : 0,
			static_cast<int>(old_extendedFrameMargins.cxLeftWidth), static_cast<int>(old_extendedFrameMargins.cxRightWidth),
			static_cast<int>(old_extendedFrameMargins.cyTopHeight), static_cast<int>(old_extendedFrameMargins.cyBottomHeight),
			static_cast<int>(passed_extendedFrameMargins.cxLeftWidth), static_cast<int>(passed_extendedFrameMargins.cxRightWidth),
			static_cast<int>(passed_extendedFrameMargins.cyTopHeight), static_cast<int>(passed_extendedFrameMargins.cyBottomHeight),
			static_cast<int>(extendedFrameMargins.cxLeftWidth), static_cast<int>(extendedFrameMargins.cxRightWidth),
			static_cast<int>(extendedFrameMargins.cyTopHeight), static_cast<int>(extendedFrameMargins.cyBottomHeight),
			old_nonclientAttribute,
			passed_nonclientAttribute,
			nonclientAttribute,
			static_cast<long>(windowRect.left), static_cast<long>(windowRect.top),
			static_cast<long>(windowRect.right), static_cast<long>(windowRect.bottom),
			static_cast<unsigned>(data->GetFrameThickness())
		);
	}

	return result;
}

#if defined(_M_ARM64)
namespace
{
	// The x64 builds force the inlined CDesktopManager::IsHighContrastMode result inside
	// CTopLevelWindow::UpdateWindowVisuals by rewriting instruction bytes that they locate
	// by scanning for x86 call and test sequences. On ARM64 22621 the bool
	// comes from IsHighContrastMode or an inlined flag read. Do not force
	// the separate rectangle-clear decision: that removes the background
	// fill. Faking the flag for the entire call also paints a black border.
	bool IsArm64CallTo(const BYTE* site, const BYTE* target) noexcept
	{
		// BL encodes a signed displacement in instructions from the call itself.
		const auto displacement = (target - site) >> 2;
		const auto expected = 0x94000000u | (static_cast<std::uint32_t>(displacement) & 0x03FFFFFFu);
		return memcmp(site, &expected, sizeof(expected)) == 0;
	}

	const UCHAR* FindArm64HighContrastCapture(std::span<const std::uint32_t> instructions)
	{
		const auto predicate = uDWM::g_versionInfo.build == os::build_w11_22h2 ?
			static_cast<const BYTE*>(uDWM::Symbol_CDesktopManager_IsHighContrastMode.get()) : nullptr;
		const UCHAR* match{};
		for (size_t i = 1; i + 3 < instructions.size(); ++i)
		{
			// BL IsHighContrastMode; UXTB w8,w0, or LDRB w9,[x8,#flag].
			// Both select exactly one of MOV wN,#1 / MOV wN,#0 via CBZ.
			const auto source = instructions[i - 1];
			const bool fromCall = source == 0x53001C08u && predicate && i >= 2 &&
				IsArm64CallTo(reinterpret_cast<const BYTE*>(&instructions[i - 2]), predicate);
			if (!fromCall && source != 0x39406909u)
			{
				continue;
			}
			const auto result = instructions[i + 1] & 31u;
			if (instructions[i] != (0x34000060u | (source & 31u)) ||
				instructions[i + 1] != (0x52800020u | result) ||
				instructions[i + 2] != 0x14000002u ||
				instructions[i + 3] != (0x52800000u | result))
			{
				continue;
			}
			FAIL_FAST_IF_FAILED_MSG(!match ? S_OK : E_UNEXPECTED, "The high-contrast capture is ambiguous");
			match = reinterpret_cast<const UCHAR*>(&instructions[i]);
		}
		FAIL_FAST_IF_FAILED_MSG(match ? S_OK : E_NOINTERFACE, "The high-contrast capture was not found");
		return match;
	}
	// x64 builds patch a second site, the inlined CTopLevelWindow::IsShadowNCAreaPart range
	// test, so the forced high-contrast branch never takes the shadow-part path. ARM64 uDWM
	// exports no symbol for that predicate, but UpdateWindowVisuals keeps the identical
	// source expression inline next to the captured bool: (part - 0x12) <= 3 followed by a
	// conditional branch to the shared path. Forcing the branch to always leave the range
	// reproduces the x64 outcome; the condition word is read at run time so only its opcode
	// class has to be recognised.
	UCHAR g_arm64ForcedHighContrast_ShadowPartTest_Instructions[]
	{
		// sub w8,w22,#0x12
		0xC8, 0x4A, 0x00, 0x51,
		// cmp w8,#3
		0x1F, 0x0D, 0x00, 0x71
	};
	std::vector<HookHelper::InstructionPatch> g_arm64ForcedHighContrastPatches{};

	// From 24H2 the ARM64 uDWM keeps both predicates out of line, exactly like x64:
	// UpdateWindowVisuals calls CDesktopManager::IsHighContrastMode once and
	// CTopLevelWindow::IsShadowNCAreaPart once (verified at 26100.1: bl sites at
	// UpdateWindowVisuals+0xBC and +0x1C4). x64 rewrites those calls into a constant AL, so
	// the ARM64 build rewrites the same calls into the same constant W0 and keeps the
	// downstream consumer code untouched. Only the encoding differs: the call site is
	// located by rebuilding the imm26 branch from the resolved callee address rather than
	// scanning a byte pattern, so a recompiled uDWM fails the match instead of overwriting
	// the wrong instruction.
	constexpr std::uint32_t Arm64MovW0True = 0x52800020u;  // mov w0, #1
	constexpr std::uint32_t Arm64MovW0False = 0x52800000u; // mov w0, #0

	const UCHAR* FindArm64UniqueCallSite(
		const UCHAR* code,
		size_t searchLength,
		const UCHAR* target,
		PCSTR description
	)
	{
		const UCHAR* match = nullptr;
		for (size_t offset = 0; offset + sizeof(std::uint32_t) <= searchLength; offset += sizeof(std::uint32_t))
		{
			if (!IsArm64CallTo(code + offset, target))
			{
				continue;
			}
			FAIL_FAST_IF_FAILED_MSG(
				match == nullptr ? S_OK : E_UNEXPECTED,
				"%hs is ambiguous",
				description
			);
			match = code + offset;
		}
		FAIL_FAST_IF_FAILED_MSG(match ? S_OK : E_NOINTERFACE, "%hs was not found", description);
		return match;
	}

	void PrepareForcedHighContrastCallPatches()
	{
		const auto visuals = static_cast<const UCHAR*>(
			uDWM::Symbol_CTopLevelWindow_UpdateWindowVisuals.get()
		);
		const auto searchLength = GlassInfra::GetArm64FunctionInstructions(visuals).size_bytes();

		const struct
		{
			const UCHAR* target;
			std::uint32_t replacement;
			PCSTR description;
		} templates[]
		{
			{
				static_cast<const UCHAR*>(uDWM::Symbol_CDesktopManager_IsHighContrastMode.get()),
				Arm64MovW0True,
				"the forced high-contrast call"
			},
			{
				static_cast<const UCHAR*>(uDWM::Symbol_CTopLevelWindow_IsShadowNCAreaPart.get()),
				Arm64MovW0False,
				"the forced shadow-part call"
			},
		};

		for (const auto& patchTemplate : templates)
		{
			const auto site = FindArm64UniqueCallSite(
				visuals,
				searchLength,
				patchTemplate.target,
				patchTemplate.description
			);
			const auto replacementBytes = reinterpret_cast<const UCHAR*>(&patchTemplate.replacement);

			auto& patch = g_arm64ForcedHighContrastPatches.emplace_back();
			patch.Prepare(
				const_cast<UCHAR*>(site),
				std::vector<UCHAR>(site, site + sizeof(std::uint32_t)),
				std::vector<UCHAR>(replacementBytes, replacementBytes + sizeof(std::uint32_t))
			);
		}
	}

	const UCHAR* FindUniqueInstructionSequence(
		const UCHAR* code,
		size_t searchLength,
		const UCHAR* expected,
		size_t expectedSize,
		PCSTR description
	)
	{
		const UCHAR* match = nullptr;
		for (size_t offset = 0; offset + expectedSize <= searchLength; offset += sizeof(std::uint32_t))
		{
			if (memcmp(code + offset, expected, expectedSize) != 0)
			{
				continue;
			}
			FAIL_FAST_IF_FAILED_MSG(
				match == nullptr ? S_OK : E_UNEXPECTED,
				"%hs is ambiguous",
				description
			);
			match = code + offset;
		}
		FAIL_FAST_IF_FAILED_MSG(match ? S_OK : E_NOINTERFACE, "%hs was not found", description);
		return match;
	}

	void PrepareForcedHighContrastPatches()
	{
		const auto visuals = static_cast<const UCHAR*>(
			uDWM::Symbol_CTopLevelWindow_UpdateWindowVisuals_ForcedHighContrast.get()
		);
		const auto instructions = GlassInfra::GetArm64FunctionInstructions(visuals);
		const auto capture = FindArm64HighContrastCapture(instructions);
		constexpr std::uint32_t nop = 0xD503201Fu;
		const auto replacement = reinterpret_cast<const UCHAR*>(&nop);
		g_arm64ForcedHighContrastPatches.emplace_back().Prepare(
			const_cast<UCHAR*>(capture),
			std::vector<UCHAR>(capture, capture + sizeof(nop)),
			std::vector<UCHAR>(replacement, replacement + sizeof(nop))
		);

		const auto shadowTest = FindUniqueInstructionSequence(
			visuals,
			instructions.size_bytes() - sizeof(std::uint32_t),
			g_arm64ForcedHighContrast_ShadowPartTest_Instructions,
			sizeof(g_arm64ForcedHighContrast_ShadowPartTest_Instructions),
			"the forced high-contrast shadow-part test"
		);
		const auto shadowTestSize = sizeof(g_arm64ForcedHighContrast_ShadowPartTest_Instructions);
		UINT branch{};
		memcpy(&branch, shadowTest + shadowTestSize, sizeof(branch));
		// Only B.cond leaves the range on "hi". B.cond stores a 19-bit word offset at bits
		// [23:5] while B stores a 26-bit one at bits [25:0], so the offset has to be
		// re-encoded rather than copied; the resulting branch must reach the same target.
		FAIL_FAST_IF_FAILED_MSG(
			(branch & 0xFF000010u) == 0x54000000u && (branch & 0xFu) == 0x8u
				? S_OK
				: E_UNEXPECTED,
			"the forced high-contrast shadow-part test does not branch with b.hi"
		);
		const auto conditionalOffset = static_cast<std::int32_t>((branch >> 5) & 0x7FFFFu);
		const auto signedOffset = (conditionalOffset & 0x40000) ? conditionalOffset - 0x80000 : conditionalOffset;
		const auto forcedBranch = 0x14000000u | (static_cast<std::uint32_t>(signedOffset) & 0x03FFFFFFu);
		FAIL_FAST_IF_FAILED_MSG(
			(static_cast<std::int32_t>(forcedBranch & 0x03FFFFFFu) - ((forcedBranch & 0x02000000u) ? 0x04000000 : 0)) == signedOffset
				? S_OK
				: E_UNEXPECTED,
			"the forced high-contrast shadow-part branch does not keep its target"
		);

		std::vector<UCHAR> shadowTestExpected(
			g_arm64ForcedHighContrast_ShadowPartTest_Instructions,
			g_arm64ForcedHighContrast_ShadowPartTest_Instructions + shadowTestSize
		);
		auto shadowTestReplacement = shadowTestExpected;
		const auto branchBytes = reinterpret_cast<const UCHAR*>(&forcedBranch);
		shadowTestReplacement.insert(shadowTestReplacement.end(), branchBytes, branchBytes + sizeof(forcedBranch));
		shadowTestExpected.insert(
			shadowTestExpected.end(),
			shadowTest + shadowTestSize,
			shadowTest + shadowTestSize + sizeof(branch)
		);

		auto& shadowPatch = g_arm64ForcedHighContrastPatches.emplace_back();
		shadowPatch.Prepare(
			const_cast<UCHAR*>(shadowTest),
			std::move(shadowTestExpected),
			std::move(shadowTestReplacement)
		);
	}

	// InstructionPatch toggles between the captured and the replacement bytes on every Apply,
	// so the same call installs the patches during Startup and removes them during Shutdown.
	void ApplyForcedHighContrastPatches()
	{
		for (auto& patch : g_arm64ForcedHighContrastPatches)
		{
			HookHelper::GetCurrentHookTransaction().Apply(patch);
		}
	}
}
#endif

HRESULT GlassFrameDemodernizer::MyCTopLevelWindow_UpdateNCAreaBackground(uDWM::CTopLevelWindow* This)
{
	uDWM::CAtlasedImage const** atlasedImagePtrs[3]{};

	auto& highContrastMode = uDWM::CDesktopManager::GetInstance()->GetIsHighContrastMode();
	const auto old_highContrastMode = highContrastMode;

	// windows 11 rtm lacks null pointer check when high contrast mode is enabled
	// so we manually add it here
	if (
		uDWM::g_versionInfo.build == os::build_w11_21h2 && 
		uDWM::g_versionInfo.revision == os::revision_21h2_rtm_0 &&
		(
			atlasedImagePtrs[0] = &This->GetNCAreaAtlasImage1(),
			atlasedImagePtrs[1] = &This->GetNCAreaAtlasImage2(),
			atlasedImagePtrs[2] = &This->GetNCAreaAtlasImage3(),

			std::any_of(
				std::begin(atlasedImagePtrs),
				std::end(atlasedImagePtrs),
				[](auto atlasedImagePtr) { return *atlasedImagePtr == nullptr; }
			)
		)
	)
	{
		const auto atlasedImageNullSentinel =
			reinterpret_cast<uDWM::CAtlasedImage const*>(g_atlasedImageNullSentinel.data());

		for (auto& atlasedImagePtr : atlasedImagePtrs)
		{
			if (*atlasedImagePtr == nullptr)
			{
				*atlasedImagePtr = atlasedImageNullSentinel;
			}
			else
			{
				atlasedImagePtr = nullptr;
			}
		}
	}
	else
	{
		memset(atlasedImagePtrs, 0, sizeof(atlasedImagePtrs));
		highContrastMode = true;
	}
	const auto highContrastFakeScope = wil::scope_exit([&highContrastMode, old_highContrastMode, &atlasedImagePtrs]
	{
		highContrastMode = old_highContrastMode;
		for (auto& atlasedImagePtr : atlasedImagePtrs)
		{
			if (atlasedImagePtr)
			{
				*atlasedImagePtr = nullptr;
				atlasedImagePtr = nullptr;
			}
		}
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
	if (uDWM::g_versionInfo.build < os::build_w11_21h2)
	{
		return;
	}

	if (
		uDWM::g_versionInfo.build == os::build_w11_21h2 &&
		uDWM::g_versionInfo.revision == os::revision_21h2_rtm_0
	)
	{
		const auto sizeOffset = uDWM::CAtlasedImage_GetSize.offset();

		g_atlasedImageNullSentinel.assign(static_cast<size_t>(sizeOffset) + sizeof(SIZE), std::byte{});
	}

#if !defined(_M_ARM64)
	auto CTopLevelWindow_UpdateWindowVisuals_Instructions =
		static_cast<UCHAR*>(uDWM::Symbol_CTopLevelWindow_UpdateWindowVisuals.get());
	const auto CDesktopManager_IsHighContrastMode_Instructions =
		static_cast<UCHAR*>(uDWM::Symbol_CDesktopManager_IsHighContrastMode.get());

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
	if (uDWM::g_versionInfo.build < os::build_w11_24h2)
	{
		i = 450'000;
		do
		{
			g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_replacedInstructions[1] = g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_Instructions[1] = CTopLevelWindow_UpdateWindowVisuals_Instructions[1];
			if (
				memcmp(
					CTopLevelWindow_UpdateWindowVisuals_Instructions,
					g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_Instructions,
					sizeof(g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_Instructions)
				) == 0
			)
			{
				std::vector<UCHAR> backup(sizeof(g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_Instructions), 0);
				memcpy_s(
					backup.data(),
					backup.size(),
					CTopLevelWindow_UpdateWindowVisuals_Instructions,
					sizeof(g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_Instructions)
				);
				g_instructionsBackup.insert_or_assign(
					CTopLevelWindow_UpdateWindowVisuals_Instructions,
					backup
				);
				g_instructionsToReplace.insert_or_assign(
					CTopLevelWindow_UpdateWindowVisuals_Instructions,
					std::vector(std::begin(g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_replacedInstructions), std::end(g_callCTopLevelWindow_IsShadowNCAreaPart_inlined_replacedInstructions))
				);
				break;
			}

			CTopLevelWindow_UpdateWindowVisuals_Instructions += 1;
			i--;
		} while (i);
	}
	else
	{
		const auto CTopLevelWindow_IsShadowNCAreaPart_Instructions =
			static_cast<UCHAR*>(uDWM::Symbol_CTopLevelWindow_IsShadowNCAreaPart.get());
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
	}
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
	for (auto& patch : g_instructionPatches)
	{
		HookHelper::GetCurrentHookTransaction().Apply(patch);
	}
#else
	// 24H2 keeps both predicates out of line, so ARM64 forces them at the same call sites
	// the x64 build rewrites. Older ARM64 builds read the high-contrast flag inline and
	// keep the shadow-part test inline, so they need the consumer-branch patterns instead.
	if (uDWM::g_versionInfo.build >= os::build_w11_24h2)
	{
		PrepareForcedHighContrastCallPatches();
	}
	else
	{
		PrepareForcedHighContrastPatches();
	}
	ApplyForcedHighContrastPatches();
#endif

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
	if (uDWM::g_versionInfo.build < os::build_w11_21h2)
	{
		return;
	}

	HookHelper::ApplyInlineHooks(
		std::initializer_list<HookHelper::DetourInfo>
		{
			{ &g_CTopLevelWindow_ValidateVisual_Org },
			{ &g_CTopLevelWindow_UpdateNCAreaBackground_Org },
			{ &g_SetMargin_Org },
		}
	);

#if !defined(_M_ARM64)
	for (auto& patch : g_instructionPatches)
	{
		HookHelper::GetCurrentHookTransaction().Apply(patch);
	}
#else
	ApplyForcedHighContrastPatches();
#endif
}

void GlassFrameDemodernizer::Cleanup()
{
	g_instructionsBackup.clear();
	g_instructionsToReplace.clear();
	g_instructionPatches.clear();
	g_atlasedImageNullSentinel.clear();
}
