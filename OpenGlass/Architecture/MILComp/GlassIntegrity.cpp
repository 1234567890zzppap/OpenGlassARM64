#include "pch.h"
#include <bit>
#include "HookHelper.hpp"
#include "uDwmProjection.hpp"
#include "dwmcoreProjection.hpp"
#include "Shared.hpp"
#include "GlassKernel.hpp"
#include "GlassIntegrity.hpp"
#include "GlassInfra.hpp"
#include "GlassSafetyZoneLayer.hpp"
#include "GlassRenderTarget.hpp"
#include "GlassCoverageSet.hpp"
#include "GlassRenderer.hpp"

using namespace OpenGlass;

namespace OpenGlass::GlassIntegrity
{
	CGlassRenderTarget* g_renderTarget{};

	CGlassRenderTarget& GetRenderTarget()
	{
		return *g_renderTarget;
	}

	HRESULT MyCOcclusionContext_CheckAndRecordOverlayCandidate(
		dwmcore::COcclusionContext* This,
		dwmcore::CVisual* visual,
		dwmcore::CCompositionSurfaceInfo* surface,
		const dwmcore::CMILMatrix& matrix,
		const dwmcore::CShape* shape,
		dwmcore::MilSourceModificationFlags flags
	);
	void MyCOcclusionContext_CollectRectangleForOcclusion(
		dwmcore::COcclusionContext* This,
		const D2D1_RECT_F& rectangle,
		bool recordVisual
	);

	HRESULT MyCCombinedGeometry_ProcessUpdate(
		dwmcore::CCombinedGeometry* This,
		dwmcore::CResourceTable* resourceTable,
		const DWM::MILCMD_COMBINEDGEOMETRY* command
	);
	void MyCVisual_SetClip(
		dwmcore::CVisual* This,
		dwmcore::CGeometry* geometry
	);
#if defined(_M_ARM64)
	void* MyCSpriteVisual_DeletingDestructor(dwmcore::CSpriteVisual* This, unsigned int flags);
#else
	void MyCSpriteVisual_Destructor(dwmcore::CSpriteVisual* This);
#endif
	bool MyCShape_AllowsOcclusion(dwmcore::CShape* This);
	HRESULT MyCGeometry_GetShapeData(
		dwmcore::CGeometry* This,
		const D2D1_SIZE_F* size,
		dwmcore::CShapePtr* shape
	);
	void MyCGeometry_Destructor(dwmcore::CGeometry* This);

	HRESULT MyCOcclusionContext_Compute(
		dwmcore::COcclusionContext* This,
		const dwmcore::CVisualTree* visualTree,
		const DWM::span<const D2D1_RECT_F>& rectangles,
		float unknown,
		const DWM::span<dwmcore::COverlayContext*>& overlays
	);
	HRESULT MyCOcclusionContext_SetDeviceTransform(
		dwmcore::COcclusionContext* This,
		const dwmcore::CMILMatrix* matrix
	);
	HRESULT MyCVisual_CollectOcclusion(
		dwmcore::CVisual* This,
		dwmcore::COcclusionContext* occlusionContext,
		dwmcore::COcclusionInfo* occlusionInfo
	);
	HRESULT MyCColorBrush_AddOcclusionInformation(
		dwmcore::CColorBrush* This,
		dwmcore::COcclusionContext* occlusionContext,
		const D2D1_SIZE_F& worldSize
	);
	void MyCOcclusionContext_Destructor(dwmcore::COcclusionContext* This);

	bool MyCOcclusionContext_IsOccluded(
		dwmcore::COcclusionContext* This,
		const D2D1_RECT_F& coverage,
		int depth,
		bool ignoreDeviceTransform
	);
	D2D1_RECT_F* MyCTreeDirty_GetOptimizedRect(
		dwmcore::CTreeDirty* This,
		D2D1_RECT_F* dirtyRect,
		UINT i,
		const D2D1_RECT_F& bounds,
		const dwmcore::COcclusionContext* occlusionContext,
		const dwmcore::CRegion* region,
		const dwmcore::CMILMatrix* matrix,
		const DWM::span<dwmcore::CVisual>& visuals
	);
	HRESULT MyCDrawingContext_DrawVisualTree(
		dwmcore::CDrawingContext* This,
		dwmcore::CVisualTree* tree,
		const DWM::MilRect3D& bounds,
		const dwmcore::COcclusionContext* occlusionContext,
		int clearMode,
		float padding,
		dwmcore::CVisual* visualOverride
	);

	Projection::Detour<dwmcore::Symbol_COcclusionContext_CheckAndRecordOverlayCandidate, &MyCOcclusionContext_CheckAndRecordOverlayCandidate> g_COcclusionContext_CheckAndRecordOverlayCandidate_Org{};
	Projection::Detour<dwmcore::Symbol_COcclusionContext_CollectRectangleForOcclusion, &MyCOcclusionContext_CollectRectangleForOcclusion> g_COcclusionContext_CollectRectangleForOcclusion_Org{};

	Projection::Detour<dwmcore::Symbol_CCombinedGeometry_ProcessUpdate, &MyCCombinedGeometry_ProcessUpdate> g_CCombinedGeometry_ProcessUpdate_Org{};
	Projection::Detour<dwmcore::Symbol_CVisual_SetClip, &MyCVisual_SetClip> g_CVisual_SetClip_Org{};
#if defined(_M_ARM64)
	Projection::Detour<dwmcore::Symbol_CSpriteVisual_DeletingDestructor, &MyCSpriteVisual_DeletingDestructor> g_CSpriteVisual_Destructor_Org{};
#else
	Projection::Detour<dwmcore::Symbol_CSpriteVisual_CSpriteVisual, &MyCSpriteVisual_Destructor> g_CSpriteVisual_Destructor_Org{};
#endif
	Projection::Detour<dwmcore::Symbol_CShape_AllowsOcclusion, &MyCShape_AllowsOcclusion> g_CShape_AllowsOcclusion_Org{};
	Projection::Detour<dwmcore::Symbol_CGeometry_GetShapeData, &MyCGeometry_GetShapeData> g_CGeometry_GetShapeData_Org{};
	Projection::Detour<dwmcore::Symbol_CGeometry_CGeometry, &MyCGeometry_Destructor> g_CGeometry_Destructor_Org{};

	Projection::Detour<dwmcore::Symbol_COcclusionContext_Compute, &MyCOcclusionContext_Compute> g_COcclusionContext_Compute_Org{};
	Projection::Detour<dwmcore::Symbol_COcclusionContext_SetDeviceTransform, &MyCOcclusionContext_SetDeviceTransform> g_COcclusionContext_SetDeviceTransform_Org{};
	Projection::Detour<dwmcore::Symbol_CVisual_CollectOcclusion, &MyCVisual_CollectOcclusion> g_CVisual_CollectOcclusion_Org{};
	decltype(&MyCColorBrush_AddOcclusionInformation) g_CColorBrush_AddOcclusionInformation_Org{ nullptr };
	decltype(&MyCColorBrush_AddOcclusionInformation)* g_CColorBrush_AddOcclusionInformation_Org_Address{ nullptr };
	HookHelper::PointerHook<&MyCColorBrush_AddOcclusionInformation> g_CColorBrush_AddOcclusionInformation_Hook;
	Projection::Detour<dwmcore::Symbol_COcclusionContext_COcclusionContext, &MyCOcclusionContext_Destructor> g_COcclusionContext_Destructor_Org{};

	Projection::Detour<dwmcore::Symbol_COcclusionContext_IsOccluded, &MyCOcclusionContext_IsOccluded> g_COcclusionContext_IsOccluded_Org{};
	Projection::Detour<dwmcore::Symbol_CTreeDirty_GetOptimizedRect, &MyCTreeDirty_GetOptimizedRect> g_CTreeDirty_GetOptimizedRect_Org{};
	Projection::Detour<dwmcore::Symbol_CDrawingContext_DrawVisualTree, &MyCDrawingContext_DrawVisualTree> g_CDrawingContext_DrawVisualTree_Org{};

#if defined(_M_ARM64)
	// The base-case fast paths in clip checking and visual collection
	// bypass our detours. Reuse the native virtual path, including overrides
	// and CFG, instead of changing the meaning of IsAxisAlignedRectangle.
	const uint32_t* FindVirtualDispatchBranch(std::span<const uint32_t> words, uintptr_t baseMethod)
	{
		const uint32_t* match{};
		for (size_t i = 4; i < words.size(); ++i)
		{
			// LDR xMethod,[xVtable,#slot]; ADRP/ADD xBase; CMP xMethod,xBase; B.NE.
			const auto load = words[i - 4];
			const auto page = words[i - 3];
			const auto add = words[i - 2];
			const auto compare = words[i - 1];
			const auto skip = words[i];
			if ((load & 0xFFC00000u) != 0xF9400000u || ((compare >> 5) & 31u) != (load & 31u) ||
				(page & 0x9F000000u) != 0x90000000u ||
				(add & 0xFFC00000u) != 0x91000000u || ((add >> 5) & 31u) != (page & 31u) ||
				(compare & 0xFFE0FC1Fu) != 0xEB00001Fu || ((compare >> 16) & 31u) != (add & 31u) ||
				(skip & 0xFF00001Fu) != 0x54000001u)
			{
				continue;
			}
			const auto pageImm = (((page >> 5) & 0x7FFFFu) << 2) | ((page >> 29) & 3u);
			const auto pages = static_cast<int32_t>(pageImm << 11) >> 11;
			const auto pcPage = reinterpret_cast<uintptr_t>(&words[i - 3]) & ~uintptr_t{ 0xFFF };
			const auto target = pcPage + static_cast<intptr_t>(pages) * 4096 + ((add >> 10) & 0xFFFu);
			const auto delta = static_cast<int32_t>(skip << 8) >> 13;
			if (target != baseMethod || delta <= 1 || static_cast<size_t>(delta) >= words.size() - i)
			{
				continue;
			}
			FAIL_FAST_IF_FAILED_MSG(!match ? S_OK : E_UNEXPECTED, "Ambiguous occlusion dispatch for %p", reinterpret_cast<void*>(baseMethod));
			match = &words[i];
		}
		FAIL_FAST_IF_FAILED_MSG(match ? S_OK : E_NOINTERFACE, "Missing occlusion dispatch for %p", reinterpret_cast<void*>(baseMethod));
		return match;
	}

	// ARM64 28000.2605+ uses the same literal in two feature paths and
	// again when writing the node flag. Zero only these local scalar loads.
	using CutoffLoads = std::array<const uint32_t*, 3>;
	CutoffLoads FindOcclusionCutoffLoads(std::span<const uint32_t> words)
	{
		CutoffLoads loads{};
		size_t count{};
		for (size_t i = 0; i < words.size(); ++i)
		{
			const auto op = words[i];
			if ((op >> 24) != 0x1Cu)
			{
				continue;
			}
			const auto literal = static_cast<ptrdiff_t>(i) + (static_cast<int32_t>(op << 8) >> 13);
			if (literal < 0 || static_cast<size_t>(literal) >= words.size() || words[literal] != std::bit_cast<uint32_t>(75000.f))
			{
				continue;
			}
			FAIL_FAST_IF_FAILED_MSG(count < loads.size() ? S_OK : E_UNEXPECTED, "Ambiguous occlusion cutoff loads");
			loads[count++] = &words[i];
		}
		if (count == 1)
		{
			return {}; // Original single-branch form, validated separately.
		}
		FAIL_FAST_IF_FAILED_MSG(count == loads.size() && words.data() + words.size() - loads.back() >= 5 ? S_OK : E_NOINTERFACE, "Incomplete occlusion cutoff sequence");
		const auto first = loads[0];
		const auto second = loads[1];
		const auto final = loads[2];
		const auto compares = [](const uint32_t* load, uint32_t op)
		{
			return (op & 0xFFE0FC1Fu) == 0x1E202010u && ((op >> 16) & 31u) == (*load & 31u) && ((op >> 5) & 31u) != (*load & 31u);
		};
		// FCMPE/B.GE; FCMPE/B.LT with complementary STRB stores;
		// MOV true; FCMPE/CSET GE; STRB into that same flag.
		const auto smallNodeDelta = static_cast<int32_t>(second[2] << 8) >> 13;
		FAIL_FAST_IF_FAILED_MSG(
			second - first >= 3 && final - second >= 5 &&
			compares(first, first[1]) && (first[2] & 0xFF00001Fu) == 0x5400000Au &&
			compares(second, second[1]) && (second[2] & 0xFF00001Fu) == 0x5400000Bu &&
			(second[3] & 0x7FFFFFE0u) == 0x52800020u && (second[4] & 0xFFC0001Fu) == (0x39000000u | (second[3] & 31u)) &&
			smallNodeDelta > 2 && smallNodeDelta < final - second - 2 && second[2 + smallNodeDelta] == (second[4] | 31u) &&
			(final[1] & 0x7FFFFFE0u) == 0x52800020u && compares(final, final[2]) &&
			(final[3] & 0xFFFFFFE0u) == 0x1A9FB7E0u && final[4] == ((second[4] & ~31u) | (final[3] & 31u))
				? S_OK : E_NOINTERFACE, "Unexpected occlusion cutoff consumers"
		);
		return loads;
	}

	const uint32_t* FindMinimumOcclusionAreaBranch(std::span<const uint32_t> words)
	{
		const uint32_t* match{};
		for (size_t i = 0; i + 3 < words.size(); ++i)
		{
			// LDR sCutoff, literal; FCMPE sArea, sCutoff; B.LT smallNode.
			const auto load = words[i];
			const auto compare = words[i + 1];
			const auto branch = words[i + 2];
			if ((load & 0xFF000000u) != 0x1C000000u ||
				(compare & 0xFFE0FC1Fu) != 0x1E202010u ||
				((compare >> 16) & 31u) != (load & 31u) ||
				((compare >> 5) & 31u) == (load & 31u) ||
				(branch & 0xFF00001Fu) != 0x5400000Bu)
			{
				continue;
			}

			// Both literal LDR and B.cond encode a signed imm19 in words.
			const auto delta = [](uint32_t op) { return static_cast<int32_t>(op << 8) >> 13; };
			const auto literal = static_cast<ptrdiff_t>(i) + delta(load);
			const auto smallNode = static_cast<ptrdiff_t>(i + 2) + delta(branch);
			if (literal < 0 || static_cast<size_t>(literal) >= words.size() ||
				smallNode < 0 || static_cast<size_t>(smallNode) >= words.size() ||
				words[literal] != std::bit_cast<uint32_t>(75000.f))
			{
				continue;
			}

			// The two paths set and clear the same collection flag. Preserve
			// the visual flag checks before the comparison and the true store.
			const auto store = words[i + 3];
			if ((store & 0xFFC00000u) != 0x39000000u || (store & 31u) == 31u ||
				words[smallNode] != (store | 31u))
			{
				continue;
			}
			FAIL_FAST_IF_FAILED_MSG(!match ? S_OK : E_UNEXPECTED, "The inlined minimum occlusion-area branch is ambiguous");
			match = &words[i + 2];
		}
		FAIL_FAST_IF_FAILED_MSG(match ? S_OK : E_NOINTERFACE, "The inlined minimum occlusion-area branch was not found");
		return match;
	}
#else
	uint16_t g_COcclusionContext_MinimumOcclusionAreaBranch_DirectCutoff_Instructions[] =
	{
		// comiss xmmN, dword ptr [rip + minimum_occlusion_area]
		0x0F, 0x2F, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc,
		// jb near skip_occlusion_collection
		0x0F, 0x82, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc
	};
	uint16_t g_COcclusionContext_MinimumOcclusionAreaBranch_LoadedCutoff_Instructions[] =
	{
		// movss xmmN, dword ptr [rip + minimum_occlusion_area]
		0xF3, 0x0F, 0x10, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc,
		// comiss xmmM, xmmN
		0x0F, 0x2F, HookHelper::c_patwc,
		// jb short below_minimum_occlusion_area. The following flag store varies by build.
		0x72, HookHelper::c_patwc
	};
	uint16_t g_COcclusionContext_MinimumOcclusionAreaCutoffLoad_Instructions[] =
	{
		// movss xmmN, dword ptr [rip + minimum_occlusion_area]
		0xF3, 0x0F, 0x10, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc, HookHelper::c_patwc
	};
	constexpr std::array<uint8_t, 6> g_COcclusionContext_MinimumOcclusionAreaBranch_NearPatchedInstructions
	{
		// nop
		0x90,
		// nop
		0x90,
		// nop
		0x90,
		// nop
		0x90,
		// nop
		0x90,
		// nop
		0x90
	};
#endif
	// ARM64: up to three cutoff loads and two devirtualized calls. x64: two loads.
	std::array<HookHelper::InstructionPatch, 5> g_COcclusionContext_OcclusionPatches{};
	size_t g_COcclusionContext_OcclusionPatchCount{};

	Util::ObjectPool<dwmcore::CD2DContext*, CGlassSafetyZoneLayer> g_safetyZonePool{};

	std::unordered_map<const dwmcore::COcclusionContext*, ULONGLONG> g_shrunkCoverageSetMap{};
	void ShrinkOccludersAboveGlass(const dwmcore::COcclusionContext* occlusionContext);

	enum class GlassSafetyZoneMode : UCHAR
	{
		Disabled,
		Visible,
		Always
	};
	GlassSafetyZoneMode g_glassSafetyZoneMode{ GlassSafetyZoneMode::Visible };

	void CheckEmergencyRecoveryHotkey()
	{
		const auto isKeyPressed = [](int key)
		{
			return (GetAsyncKeyState(key) & 0x8000);
		};
		if (
			isKeyPressed(VK_CONTROL) &&
			isKeyPressed(VK_SHIFT) &&
			(isKeyPressed(VK_LWIN) || isKeyPressed(VK_RWIN)) &&
			(isKeyPressed('X') || isKeyPressed('Q'))
		)
		{
			__fastfail(HRESULT_FROM_WIN32(ERROR_POSSIBLE_DEADLOCK));
		}
	}

	struct UnoccludedDirtyRegionCalculationContext
	{
		const dwmcore::COcclusionContext* occlusionContext;

		void Enter(const dwmcore::COcclusionContext* context)
		{
			if (g_glassSafetyZoneMode != GlassSafetyZoneMode::Disabled && context)
			{
				occlusionContext = context;
			}
		}
		void Leave()
		{
			if (occlusionContext)
			{
				occlusionContext = nullptr;
			}
		}
		bool IsActive()
		{
			return occlusionContext != nullptr;
		}
	};
	using udrcc_leave_scope_exit = wil::unique_any<UnoccludedDirtyRegionCalculationContext*, decltype(&UnoccludedDirtyRegionCalculationContext::Leave), &UnoccludedDirtyRegionCalculationContext::Leave, wil::details::pointer_access_none>;
	[[nodiscard]] inline udrcc_leave_scope_exit EnterUnoccludedDirtyRegionCalculationContext(UnoccludedDirtyRegionCalculationContext* pudrcc, const dwmcore::COcclusionContext* context) noexcept
	{
		pudrcc->Enter(context);
		return udrcc_leave_scope_exit{ pudrcc };
	}
	UnoccludedDirtyRegionCalculationContext g_calculationContext{};

	dwmcore::CShape* g_shape{ nullptr };
	dwmcore::CGeometry* g_geometry{ nullptr };
	dwmcore::CVisual* g_glassVisualForCollectingOcclusion{ nullptr };

	struct CCollectedOcclusionRectangle
	{
		dwmcore::COcclusionContext* context{};
		D2D1_RECT_F rectangle{};
		int depth{ -1 };
	};
	CCollectedOcclusionRectangle g_lastCollectedOcclusionRectangle{};
}

void GlassIntegrity::ShrinkOccludersAboveGlass(const dwmcore::COcclusionContext* occlusionContext)
{
	const auto frameId = occlusionContext->GetFrameId();
	const auto expansion = GlassKernel::GetBlurExpansion();

	if (!expansion)
	{
		return;
	}
	const auto glassCoverageSet = CArrayBasedGlassCoverageSet::GetOrCreate(occlusionContext);
	if (!glassCoverageSet || glassCoverageSet->IsEmpty())
	{
		return;
	}
	if (g_shrunkCoverageSetMap[occlusionContext] == frameId)
	{
		return;
	}
	else
	{
		g_shrunkCoverageSetMap[occlusionContext] = frameId;
	}

	enum ShrinkSide
	{
		ShrinkSide_Left,
		ShrinkSide_Top,
		ShrinkSide_Right,
		ShrinkSide_Bottom
	};
	std::unordered_set<const dwmcore::CZOrderedRect*> visibleGlassSet{};

	const auto coverageSet = occlusionContext->GetArrayBasedCoverageSet();
	const auto matrix = occlusionContext->GetDeviceTransform();
	for (const auto& glassRegion : glassCoverageSet->GetViews())
	{
		if (
			!occlusionContext->IsOccluded(
				glassRegion.m_transformedRect,
				glassRegion.m_depth,
				true
			)
		)
		{
			visibleGlassSet.insert(&glassRegion);
		}
	}

	const auto collectAndTryShrinkOccluders = [visibleGlassSet, expansion, &matrix, occlusionContext, coverageSet, frameId](auto&& views)
	{
		using CZOrderedRectT = std::remove_reference_t<decltype(views)>::value_type;
		std::unordered_map<CZOrderedRectT*, std::bitset<4>> targetOccluderSet{};

		for (const auto& glassRegion : visibleGlassSet)
		{
			for (auto& occluder : views)
			{
				if (occluder.m_depth >= glassRegion->m_depth)
				{
					break;
				}

				const D2D1_RECT_F& glassRect = glassRegion->m_transformedRect;
				if (
					!wil::rect_is_empty(occluder.m_transformedRect) &&
					std::abs(wil::rect_height(occluder.m_transformedRect) * wil::rect_width(occluder.m_transformedRect)) > 1.f &&

					RectF::DoesIntersectUnsafe(occluder.m_transformedRect, glassRect)
				)
				{
					std::bitset<4> sides{};
					if (occluder.m_transformedRect.left > glassRect.left)
					{
						sides.set(ShrinkSide_Left, true);
					}
					if (occluder.m_transformedRect.top > glassRect.top)
					{
						sides.set(ShrinkSide_Top, true);
					}
					if (occluder.m_transformedRect.right < glassRect.right)
					{
						sides.set(ShrinkSide_Right, true);
					}
					if (occluder.m_transformedRect.bottom < glassRect.bottom)
					{
						sides.set(ShrinkSide_Bottom, true);
					}
					targetOccluderSet.try_emplace(&occluder, sides).first->second |= sides;
				}
			}
		}

		for (auto& [occluder, sides] : targetOccluderSet)
		{
			auto& originalRect = occluder->m_originalRect;

			if (sides.test(ShrinkSide_Left))
			{
				originalRect.left += expansion;
			}
			if (sides.test(ShrinkSide_Top))
			{
				originalRect.top += expansion;
			}
			if (sides.test(ShrinkSide_Right))
			{
				originalRect.right -= expansion;
			}
			if (sides.test(ShrinkSide_Bottom))
			{
				originalRect.bottom -= expansion;
			}

			if (wil::rect_is_empty(originalRect))
			{
				originalRect = {};
			}
			occluder->UpdateDeviceRect(matrix);
		}
	};

	collectAndTryShrinkOccluders(coverageSet->GetOccluderArray()->views());
}

void GlassIntegrity::MyCOcclusionContext_CollectRectangleForOcclusion(
	dwmcore::COcclusionContext* This,
	const D2D1_RECT_F& rectangle,
	bool recordVisual
)
{
	g_lastCollectedOcclusionRectangle = {
		This,
		rectangle,
		static_cast<int>(This->GetCurrentZ())
	};
	g_COcclusionContext_CollectRectangleForOcclusion_Org(This, rectangle, recordVisual);
}

HRESULT GlassIntegrity::MyCOcclusionContext_CheckAndRecordOverlayCandidate(
	dwmcore::COcclusionContext* This,
	dwmcore::CVisual* visual,
	dwmcore::CCompositionSurfaceInfo* surface,
	const dwmcore::CMILMatrix& matrix,
	const dwmcore::CShape* shape,
	dwmcore::MilSourceModificationFlags flags
)
{
	const auto collected = std::exchange(g_lastCollectedOcclusionRectangle, {});
	const auto depth = static_cast<int>(This->GetCurrentZ());
	D2D1_RECT_F deviceBounds{};
	if (shape)
	{
		D2D1_RECT_F bounds{};
		if (SUCCEEDED(shape->GetTightBounds(&bounds, This->GetWorldTransform())))
		{
			deviceBounds = This->PageInPixelsRectToDeviceRect(bounds);
		}
	}
	else if (
		collected.context == This &&
		collected.depth == depth
	)
	{
		const auto worldBounds = RectF::Transform2DBounds(
			collected.rectangle,
			This->GetWorldTransform()->GetD3DMatrix()
		);
		deviceBounds = This->PageInPixelsRectToDeviceRect(worldBounds);
	}

	if (!wil::rect_is_empty(deviceBounds) && GlassKernel::GetBlurExpansion())
	{
		const auto glassCoverageSet = CArrayBasedGlassCoverageSet::GetOrCreate(This);
		if (glassCoverageSet && glassCoverageSet->IsPartiallyCovered(deviceBounds, depth))
		{
			return S_OK;
		}
	}
	return g_COcclusionContext_CheckAndRecordOverlayCandidate_Org(
		This,
		visual,
		surface,
		matrix,
		shape,
		flags
	);
}

HRESULT GlassIntegrity::MyCCombinedGeometry_ProcessUpdate(
	dwmcore::CCombinedGeometry* This,
	dwmcore::CResourceTable* resourceTable,
	const dwmcore::MILCMD_COMBINEDGEOMETRY* command
)
{
	g_glassStatusByGeometry[This] = command->GeometryCombineMode;

	// command is from kernel, we can't modify it directly,
	// so we create a copy of it on stack and modify the copy before passing to original function
	auto patchedCommand = *command;
	if (command->hGeometry1 == 0 || command->hGeometry2 == 0)
	{
		patchedCommand.GeometryCombineMode = D2D1_COMBINE_MODE_UNION;
	}
	else
	{
		patchedCommand.GeometryCombineMode = D2D1_COMBINE_MODE_INTERSECT;
	}
	return g_CCombinedGeometry_ProcessUpdate_Org(This, resourceTable, &patchedCommand);
}
void GlassIntegrity::MyCVisual_SetClip(
	dwmcore::CVisual* This,
	dwmcore::CGeometry* geometry
)
{
	if (HookHelper::get_vftable_from(This) == dwmcore::CSpriteVisual::vftable)
	{
		if (geometry && HookHelper::get_vftable_from(geometry) == dwmcore::CCombinedGeometry::vftable)
		{
			g_glassVisualSet.insert(This);
		}
		else
		{
			g_glassVisualSet.erase(This);
		}
	}

	return g_CVisual_SetClip_Org(This, geometry);
}

#if defined(_M_ARM64)
void* GlassIntegrity::MyCSpriteVisual_DeletingDestructor(dwmcore::CSpriteVisual* This, unsigned int flags)
{
	g_glassVisualSet.erase(This);
	return g_CSpriteVisual_Destructor_Org(This, flags);
}
#else
void GlassIntegrity::MyCSpriteVisual_Destructor(dwmcore::CSpriteVisual* This)
{
	g_glassVisualSet.erase(This);
	return g_CSpriteVisual_Destructor_Org(This);
}
#endif

bool GlassIntegrity::MyCShape_AllowsOcclusion(dwmcore::CShape* This)
{
	if (
		This == g_shape &&
		HookHelper::get_vftable_from(g_geometry) == dwmcore::CCombinedGeometry::vftable
	)
	{
		return true;
	}

	return g_CShape_AllowsOcclusion_Org(This);
}
HRESULT GlassIntegrity::MyCGeometry_GetShapeData(
	dwmcore::CGeometry* This,
	const D2D1_SIZE_F* size,
	dwmcore::CShapePtr* shape
)
{
	const auto hr = g_CGeometry_GetShapeData_Org(This, size, shape);
	g_geometry = This;
	g_shape = shape->get();

	return hr;
}

void GlassIntegrity::MyCGeometry_Destructor(dwmcore::CGeometry* This)
{
	g_glassStatusByGeometry.erase(This);
	return g_CGeometry_Destructor_Org(This);
}

HRESULT GlassIntegrity::MyCOcclusionContext_Compute(
	dwmcore::COcclusionContext* This,
	const dwmcore::CVisualTree* visualTree,
	const DWM::span<const D2D1_RECT_F>& rectangles,
	float unknown,
	const DWM::span<dwmcore::COverlayContext*>& overlays
)
{
	CheckEmergencyRecoveryHotkey();

	HRESULT hr{ S_OK };
	if (const auto glassCoverageSet = CArrayBasedGlassCoverageSet::GetOrCreate(This); glassCoverageSet)
	{
		glassCoverageSet->Clear();
	}
	const auto expansion = GlassKernel::GetBlurExpansion();
	if (
		expansion &&
		rectangles.length
	)
	{
		const auto extendedRectangles = std::make_unique_for_overwrite<D2D1_RECT_F[]>(rectangles.length);
		memcpy_s(
			extendedRectangles.get(),
			rectangles.length * sizeof(D2D1_RECT_F),
			rectangles.data,
			rectangles.length * sizeof(D2D1_RECT_F)
		);
		for (auto& rectangle : std::span{ extendedRectangles.get(), rectangles.length })
		{
			rectangle.left -= expansion * 2.f;
			rectangle.top -= expansion * 2.f;
			rectangle.right += expansion * 2.f;
			rectangle.bottom += expansion * 2.f;
		}

		hr = g_COcclusionContext_Compute_Org(
			This,
			visualTree,
			DWM::span<const D2D1_RECT_F>{ rectangles.length, extendedRectangles.get() },
			unknown,
			overlays
		);
	}
	else
	{
		hr = g_COcclusionContext_Compute_Org(
			This,
			visualTree,
			rectangles,
			unknown,
			overlays
		);
	}

	return hr;
}

HRESULT GlassIntegrity::MyCOcclusionContext_SetDeviceTransform(
	dwmcore::COcclusionContext* This,
	const dwmcore::CMILMatrix* matrix
)
{
	if (
		const auto glassCoverageSet = CArrayBasedGlassCoverageSet::GetOrCreate(This);
		glassCoverageSet
	)
	{
		glassCoverageSet->SetDeviceTransform(matrix);
	}
	return g_COcclusionContext_SetDeviceTransform_Org(This, matrix);
}

HRESULT GlassIntegrity::MyCVisual_CollectOcclusion(
	dwmcore::CVisual* This,
	dwmcore::COcclusionContext* occlusionContext,
	dwmcore::COcclusionInfo* occlusionInfo
)
{
	g_glassVisualForCollectingOcclusion = g_glassVisualSet.contains(This) ? This : nullptr;
	const auto collectOcclusionScope = wil::scope_exit([]
	{
		g_glassVisualForCollectingOcclusion = nullptr;
	});
	return g_CVisual_CollectOcclusion_Org(This, occlusionContext, occlusionInfo);
}

HRESULT GlassIntegrity::MyCColorBrush_AddOcclusionInformation(
	dwmcore::CColorBrush* This,
	dwmcore::COcclusionContext* occlusionContext,
	const D2D1_SIZE_F& worldSize
)
{
	if (g_glassVisualForCollectingOcclusion)
	{
		HRESULT hr{ S_OK };

		const auto geometry = g_glassVisualForCollectingOcclusion->GetClipNoRef();
		if (!geometry)
		{
			return hr;
		}

		dwmcore::CShapePtr geometryShape{};
		if (
			FAILED(geometry->GetShapeData(nullptr, &geometryShape)) ||
			!geometryShape ||
			geometryShape->IsEmpty()
		)
		{
			return hr;
		}

		auto color = Color::sRGBToscRGB(This->GetColor(), 1.f);
		const auto expansion = GlassKernel::GetBlurExpansion();
		const auto active = GlassIntegrity::g_glassStatusByGeometry[geometry].test(0);
		const auto maximized = GlassIntegrity::g_glassStatusByGeometry[geometry].test(1);

		if (
			GlassKernel::CRealizedGlassColorizationParameters realizedGlassColorizationParameters;
			color.a = 1.f,
			realizedGlassColorizationParameters = GlassKernel::RealizeWindowColorization(
				GlassKernel::GetBaseColor(Shared::IsTransparencyDisabled(), maximized),
				GlassKernel::GetSourceColor(active),
				GlassKernel::GetColorizationOpacity(active, maximized),
				Shared::IsTransparencyDisabled(),
				false
			),
			Shared::IsTransparencyDisabled() ||
			Shared::IsGlassFullyOpaque(
				realizedGlassColorizationParameters.color.a,
				realizedGlassColorizationParameters.blurBalance,
				realizedGlassColorizationParameters.afterglowBalance
			)
		)
		{
			UINT count{};
			if (!geometryShape->IsRectangles(&count))
			{
				return hr;
			}
			const auto rectangles = std::make_unique_for_overwrite<D2D1_RECT_F[]>(count);
			if (!geometryShape->GetRectangles(rectangles.get(), count))
			{
				return hr;
			}

			for (const auto& rect : std::span{ rectangles.get(), count })
			{
				occlusionContext->CollectRectangleForOcclusion(rect, false);
			}
		}
		// here are the glass regions
		else if (expansion)
		{
			if (const auto glassCoverageSet = CArrayBasedGlassCoverageSet::GetOrCreate(occlusionContext, true); glassCoverageSet)
			{
				D2D1_RECT_F bounds{};
				RETURN_IF_FAILED(geometryShape->GetTightBounds(&bounds, occlusionContext->GetWorldTransform()));
				if (
					!wil::rect_is_empty(bounds) &&
					std::abs(wil::rect_height(bounds) * wil::rect_width(bounds)) > 1.f
				)
				{
					glassCoverageSet->Add(
						bounds,
						occlusionContext->GetCurrentZ(),
						occlusionContext->GetDeviceTransform()
					);
				}
			}
		}

		return S_OK;
	}

	return g_CColorBrush_AddOcclusionInformation_Org(This, occlusionContext, worldSize);
}

void GlassIntegrity::MyCOcclusionContext_Destructor(dwmcore::COcclusionContext* This)
{
	if (g_lastCollectedOcclusionRectangle.context == This)
	{
		g_lastCollectedOcclusionRectangle = {};
	}
	CArrayBasedGlassCoverageSet::Remove(This);
	g_shrunkCoverageSetMap.erase(This);
	return g_COcclusionContext_Destructor_Org(This);
}

bool GlassIntegrity::MyCOcclusionContext_IsOccluded(
	dwmcore::COcclusionContext* This,
	const D2D1_RECT_F& coverage,
	int depth,
	bool ignoreDeviceTransform
)
{
	auto occluded = g_COcclusionContext_IsOccluded_Org(
		This,
		coverage,
		depth,
		ignoreDeviceTransform
	);

	const auto expansion = GlassKernel::GetBlurExpansion();
	if (!expansion || !g_calculationContext.IsActive())
	{
		return occluded;
	}

	const auto glassCoverageSet = CArrayBasedGlassCoverageSet::GetOrCreate(This);

	if (
		glassCoverageSet &&
		!glassCoverageSet->IsEmpty() &&
		glassCoverageSet->IsPartiallyCovered(This->PageInPixelsRectToDeviceRect(coverage), depth)
	)
	{
		const D2D1_RECT_F extendedCoverage
		{
			coverage.left - expansion,
			coverage.top - expansion,
			coverage.right + expansion,
			coverage.bottom + expansion
		};

		occluded = g_COcclusionContext_IsOccluded_Org(
			This,
			extendedCoverage,
			depth,
			ignoreDeviceTransform
		);

		if (!occluded)
		{
			// coverage is actually paged dirty rect
			const_cast<D2D1_RECT_F&>(coverage) = extendedCoverage;
		}
	}

	return occluded;
}
D2D1_RECT_F* GlassIntegrity::MyCTreeDirty_GetOptimizedRect(
	dwmcore::CTreeDirty* This,
	D2D1_RECT_F* dirtyRect,
	UINT i,
	const D2D1_RECT_F& bounds,
	const dwmcore::COcclusionContext* occlusionContext,
	const dwmcore::CRegion* region,
	const dwmcore::CMILMatrix* matrix,
	const DWM::span<dwmcore::CVisual>& visuals
)
{
	const auto calculationScope = EnterUnoccludedDirtyRegionCalculationContext(
		&g_calculationContext,
		occlusionContext->GetFrameId() == dwmcore::GetCurrentFrameId() ? occlusionContext : nullptr
	);
	return g_CTreeDirty_GetOptimizedRect_Org(
		This,
		dirtyRect,
		i,
		bounds,
		occlusionContext,
		region,
		matrix,
		visuals
	);
}
HRESULT GlassIntegrity::MyCDrawingContext_DrawVisualTree(
	dwmcore::CDrawingContext* This,
	dwmcore::CVisualTree* tree,
	const DWM::MilRect3D& bounds,
	const dwmcore::COcclusionContext* occlusionContext,
	int clearMode,
	float padding,
	dwmcore::CVisual* visualOverride
)
{
	// Keep each nested tree's target views alive only until that draw returns.
	CGlassRenderTarget target;
	const auto previousTarget = std::exchange(g_renderTarget, &target);
	const auto restoreTarget = wil::scope_exit([previousTarget]
	{
		g_renderTarget = previousTarget;
	});

	HRESULT hr{ S_OK };
	const auto& rectangle = bounds.rectangle;

	const auto safetyZonePoolCleanup = wil::scope_exit([]
	{
		g_safetyZonePool.Cleanup(std::chrono::seconds{ 30 });
	});

	do
	{
		if (g_glassSafetyZoneMode == GlassSafetyZoneMode::Disabled)
		{
			break;
		}

		if (
			!occlusionContext ||
			(
				dwmcore::g_versionInfo.build >= os::build_w10_2004 &&
				occlusionContext->GetFrameId() != dwmcore::GetCurrentFrameId()
			)
		)
		{
			break;
		}

		const auto expansion = GlassKernel::GetBlurExpansion();
		if (!expansion)
		{
			break;
		}

		occlusionContext->SetDeviceTransform(This->GetDeviceTransform());
		const auto transformedRect = occlusionContext->PageInPixelsRectToDeviceRect(rectangle);
		const auto glassCoverageSet = CArrayBasedGlassCoverageSet::GetOrCreate(occlusionContext);

		if (
			g_glassSafetyZoneMode != GlassSafetyZoneMode::Always &&
			(
				!glassCoverageSet ||
				glassCoverageSet->IsEmpty() ||
				!glassCoverageSet->IsVisible(transformedRect, occlusionContext)
			)
		)
		{
			break;
		}

		ShrinkOccludersAboveGlass(occlusionContext);

		const auto d2dContext = This->GetD3DDevice()->GetD2DContext();
		const auto context = d2dContext->GetDeviceContext();

		if (!context)
		{
			break;
		}

		LOG_IF_FAILED(This->ApplyRenderStateInternal(false)); // apply clip and other states
		LOG_IF_FAILED(This->FlushD2D()); // flush previous draw calls
		d2dContext->EnsureBeginDraw(); // refresh d2d selected target

		auto safetyZoneLayer = g_safetyZonePool.Acquire(d2dContext);
		const auto safetyZoneLayerScope = wil::scope_exit([&]
		{
			g_safetyZonePool.Release(d2dContext, std::move(safetyZoneLayer));
		});

		// DrawVisualTree consumes all six coordinates, including during CVI capture.
		// Expand only XY while preserving the caller's front/back depth interval.
		auto extendedBounds = bounds;
		if (
			hr = safetyZoneLayer->Push(
				context,
				This->GetDeviceTransform()->GetD3DMatrix(),
				false,
				rectangle,
				expansion,
				extendedBounds.rectangle
			);
			FAILED(hr)
		)
		{
			LOG_HR(hr);
			break;
		}

		hr = g_CDrawingContext_DrawVisualTree_Org(This, tree, extendedBounds, occlusionContext, clearMode, padding, visualOverride);

		LOG_IF_FAILED(This->ApplyRenderStateInternal(false)); // apply clip and other states
		LOG_IF_FAILED(This->FlushD2D()); // flush previous draw calls

		safetyZoneLayer->Pop();

#ifdef _DEBUG
		if (GetAsyncKeyState(VK_SHIFT))
		{
			winrt::com_ptr<ID2D1SolidColorBrush> brush{};
			context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Green), brush.put());
			context->DrawRectangle(rectangle, brush.get());
		}
#endif

		return hr;
	}
	while (false);

	hr = g_CDrawingContext_DrawVisualTree_Org(This, tree, bounds, occlusionContext, clearMode, padding, visualOverride);

	return hr;
}

void GlassIntegrity::DestroyDeviceResources(dwmcore::CD2DContext* d2dContext)
{
	g_safetyZonePool.Cleanup(std::chrono::seconds{ 0 }, d2dContext);
}

void GlassIntegrity::Update([[maybe_unused]] GlassEngine::UpdateType type)
{
	if (type & GlassEngine::UpdateType::Backdrop)
	{
		g_glassSafetyZoneMode = static_cast<GlassSafetyZoneMode>(std::clamp(GlassEngine::GetDwordFromRegistry(L"GlassSafetyZoneMode", 1), 0ul, 2ul));
	}
}

void GlassIntegrity::Startup()
{
	const auto preSubgraph = reinterpret_cast<const uint8_t*>(
		dwmcore::Symbol_COcclusionContext_PreSubgraph.get()
	);
#if !defined(_M_ARM64)
	const std::span searchRange{ preSubgraph, 0x2000 };
	const auto directCutoffMatch = HookHelper::FindPattern(
		searchRange,
		g_COcclusionContext_MinimumOcclusionAreaBranch_DirectCutoff_Instructions
	);
	const auto loadedCutoffMatch = HookHelper::FindPattern(
		searchRange,
		g_COcclusionContext_MinimumOcclusionAreaBranch_LoadedCutoff_Instructions
	);
	FAIL_FAST_IF_FAILED_MSG(
		(directCutoffMatch || loadedCutoffMatch) ? S_OK : E_NOINTERFACE,
		"The inlined minimum occlusion-area branch was not found"
	);
	FAIL_FAST_IF_FAILED_MSG(
		!(directCutoffMatch && loadedCutoffMatch) ? S_OK : E_UNEXPECTED,
		"The inlined minimum occlusion-area branch is ambiguous"
	);
	const auto ensureUniqueMatch = [&searchRange](const uint8_t* match, std::span<const uint16_t> pattern)
	{
		if (!match)
		{
			return;
		}
		const auto matchOffset = static_cast<size_t>(match - searchRange.data());
		const auto remaining = searchRange.subspan(matchOffset + 1);
		FAIL_FAST_IF_FAILED_MSG(
			!HookHelper::FindPattern(remaining, pattern) ? S_OK : E_UNEXPECTED,
			"The inlined minimum occlusion-area branch is ambiguous"
		);
	};
	ensureUniqueMatch(directCutoffMatch, g_COcclusionContext_MinimumOcclusionAreaBranch_DirectCutoff_Instructions);
	ensureUniqueMatch(loadedCutoffMatch, g_COcclusionContext_MinimumOcclusionAreaBranch_LoadedCutoff_Instructions);

	int32_t cutoffDisplacement{};
	const uint8_t* cutoffAddress{};
#endif
	FAIL_FAST_IF_FAILED_MSG(
		g_COcclusionContext_OcclusionPatchCount == 0 ? S_OK : E_UNEXPECTED,
		"Occlusion patches were already prepared"
	);
	const auto preparePatch = [](uint8_t* location, std::span<const uint8_t> patchedInstructions)
	{
		FAIL_FAST_IF_FAILED_MSG(
			g_COcclusionContext_OcclusionPatchCount < g_COcclusionContext_OcclusionPatches.size() ? S_OK : E_UNEXPECTED,
			"Too many occlusion patches"
		);
		const auto patchIndex = g_COcclusionContext_OcclusionPatchCount++;
		auto& patch = g_COcclusionContext_OcclusionPatches[patchIndex];
		std::array<uint8_t, 8> originalInstructions{};
		FAIL_FAST_IF_FAILED_MSG(
			patchedInstructions.size() <= originalInstructions.size() ? S_OK : E_INVALIDARG,
			"Occlusion patch is too large"
		);
		const auto original = std::span{ originalInstructions }.first(patchedInstructions.size());
		memcpy(original.data(), location, original.size());
		patch.Prepare(location, original, patchedInstructions);
		HookHelper::GetCurrentHookTransaction().Apply(patch);
	};
#if defined(_M_ARM64)
	const auto words = GlassInfra::GetArm64FunctionInstructions(preSubgraph);
	if (const auto loads = FindOcclusionCutoffLoads(words); loads.front())
	{
		for (const auto load : loads)
		{
			const auto zero = 0x1E2703E0u | (*load & 31u); // FMOV Sd, WZR
			preparePatch(reinterpret_cast<uint8_t*>(const_cast<uint32_t*>(load)), std::bit_cast<std::array<uint8_t, 4>>(zero));
		}
	}
	else
	{
		const auto branch = FindMinimumOcclusionAreaBranch(words);
		constexpr auto nop = std::bit_cast<std::array<uint8_t, 4>>(0xD503201Fu);
		preparePatch(reinterpret_cast<uint8_t*>(const_cast<uint32_t*>(branch)), nop);
	}

	const auto restoreVirtualDispatch = [&preparePatch](const BYTE* caller, auto baseMethod)
	{
		const auto site = FindVirtualDispatchBranch(
			GlassInfra::GetArm64FunctionInstructions(caller), reinterpret_cast<uintptr_t>(baseMethod)
		);
		// B.NE -> B to the same validated forward target. Neither changes NZCV.
		const auto jump = 0x14000000u | ((*site >> 5) & 0x7FFFFu);
		preparePatch(reinterpret_cast<uint8_t*>(const_cast<uint32_t*>(site)), std::bit_cast<std::array<uint8_t, 4>>(jump));
	};
	restoreVirtualDispatch(dwmcore::Symbol_COcclusionContext_CheckClipAllowsOcclusion.get(), dwmcore::Symbol_CShape_AllowsOcclusion.get());
	restoreVirtualDispatch(dwmcore::Symbol_COcclusionContext_VisualCollectionDispatch.get(), dwmcore::Symbol_CVisual_CollectOcclusion.get());
#else
	if (directCutoffMatch)
	{
		FAIL_FAST_IF_FAILED_MSG(
			(directCutoffMatch[2] & 0xC7) == 0x05 ? S_OK : E_UNEXPECTED,
			"The minimum occlusion-area comparison does not use RIP-relative memory"
		);
		memcpy(&cutoffDisplacement, directCutoffMatch + 3, sizeof(cutoffDisplacement));
		cutoffAddress = directCutoffMatch + 7 + cutoffDisplacement;
		preparePatch(
			const_cast<uint8_t*>(directCutoffMatch + 7),
			g_COcclusionContext_MinimumOcclusionAreaBranch_NearPatchedInstructions
		);
	}
	else
	{
		FAIL_FAST_IF_FAILED_MSG(
			(loadedCutoffMatch[3] & 0xC7) == 0x05 ? S_OK : E_UNEXPECTED,
			"The minimum occlusion-area load does not use RIP-relative memory"
		);
		FAIL_FAST_IF_FAILED_MSG(
			(loadedCutoffMatch[10] & 0xC0) == 0xC0 &&
			((loadedCutoffMatch[3] >> 3) & 7) == (loadedCutoffMatch[10] & 7) ? S_OK : E_UNEXPECTED,
			"The minimum occlusion-area comparison does not use the loaded cutoff"
		);
		memcpy(&cutoffDisplacement, loadedCutoffMatch + 4, sizeof(cutoffDisplacement));
		cutoffAddress = loadedCutoffMatch + 8 + cutoffDisplacement;

		std::array<const uint8_t*, 2> cutoffLoads{};
		size_t cutoffLoadCount{};
		for (size_t searchOffset = 0; searchOffset < searchRange.size();)
		{
			const auto remaining = searchRange.subspan(searchOffset);
			const auto cutoffLoad = HookHelper::FindPattern(
				remaining,
				g_COcclusionContext_MinimumOcclusionAreaCutoffLoad_Instructions
			);
			if (!cutoffLoad)
			{
				break;
			}

			searchOffset = static_cast<size_t>(cutoffLoad - searchRange.data()) + 1;
			if ((cutoffLoad[3] & 0xC7) != 0x05)
			{
				continue;
			}

			int32_t displacement{};
			memcpy(&displacement, cutoffLoad + 4, sizeof(displacement));
			if (cutoffLoad + 8 + displacement != cutoffAddress)
			{
				continue;
			}

			FAIL_FAST_IF_FAILED_MSG(
				cutoffLoadCount < cutoffLoads.size() ? S_OK : E_UNEXPECTED,
				"Too many minimum occlusion-area cutoff loads were found"
			);
			cutoffLoads[cutoffLoadCount++] = cutoffLoad;
		}
		FAIL_FAST_IF_FAILED_MSG(
			cutoffLoadCount == cutoffLoads.size() ? S_OK : E_NOINTERFACE,
			"The minimum occlusion-area cutoff loads were not found"
		);

		for (const auto cutoffLoad : cutoffLoads)
		{
			const auto cutoffRegister = (cutoffLoad[3] >> 3) & 7;
			const std::array<uint8_t, 8> zeroCutoffInstructions
			{
				// xorps xmmN, xmmN using this load's destination register
				0x0F, 0x57, static_cast<uint8_t>(0xC0 | (cutoffRegister << 3) | cutoffRegister),
				// nop
				0x90, 0x90, 0x90, 0x90, 0x90
			};
			preparePatch(const_cast<uint8_t*>(cutoffLoad), zeroCutoffInstructions);
		}
	}
	float cutoff{};
	memcpy(&cutoff, cutoffAddress, sizeof(cutoff));
	FAIL_FAST_IF_FAILED_MSG(cutoff == 75000.f ? S_OK : E_UNEXPECTED, "The minimum occlusion-area cutoff is unexpected");
#endif

	if (!g_CColorBrush_AddOcclusionInformation_Org)
	{
		g_CColorBrush_AddOcclusionInformation_Org_Address =
			dwmcore::CColorBrush_AddOcclusionInformation_VtableSlot.address(dwmcore::CColorBrush::vftable);
		g_CColorBrush_AddOcclusionInformation_Hook.Prepare(
			g_CColorBrush_AddOcclusionInformation_Org_Address,
			&g_CColorBrush_AddOcclusionInformation_Org
		);
		HookHelper::GetCurrentHookTransaction().Apply(g_CColorBrush_AddOcclusionInformation_Hook);
	}

	HookHelper::ApplyInlineHooks(
		std::initializer_list<HookHelper::DetourInfo>
		{
			{ &g_COcclusionContext_CheckAndRecordOverlayCandidate_Org },
			{ &g_COcclusionContext_CollectRectangleForOcclusion_Org },

			{ &g_CCombinedGeometry_ProcessUpdate_Org },
			{ &g_CVisual_SetClip_Org },
			{ &g_CSpriteVisual_Destructor_Org },
			{ &g_CShape_AllowsOcclusion_Org },
			{ &g_CGeometry_GetShapeData_Org },
			{ &g_CGeometry_Destructor_Org },

			{ &g_COcclusionContext_Compute_Org },
			{ &g_COcclusionContext_SetDeviceTransform_Org },
			{ &g_CVisual_CollectOcclusion_Org },
			{ &g_COcclusionContext_Destructor_Org },

			{ &g_COcclusionContext_IsOccluded_Org },
			{ &g_CTreeDirty_GetOptimizedRect_Org },
			{ &g_CDrawingContext_DrawVisualTree_Org },
		}
	);
}

void GlassIntegrity::Shutdown()
{
	for (size_t i = 0; i < g_COcclusionContext_OcclusionPatchCount; ++i)
	{
		HookHelper::GetCurrentHookTransaction().Apply(g_COcclusionContext_OcclusionPatches[i]);
	}

	HookHelper::ApplyInlineHooks(
		std::initializer_list<HookHelper::DetourInfo>
		{
			{ &g_COcclusionContext_CheckAndRecordOverlayCandidate_Org },
			{ &g_COcclusionContext_CollectRectangleForOcclusion_Org },

			{ &g_CCombinedGeometry_ProcessUpdate_Org },
			{ &g_CVisual_SetClip_Org },
			{ &g_CSpriteVisual_Destructor_Org },
			{ &g_CShape_AllowsOcclusion_Org },
			{ &g_CGeometry_GetShapeData_Org },
			{ &g_CGeometry_Destructor_Org },

			{ &g_COcclusionContext_Compute_Org },
			{ &g_COcclusionContext_SetDeviceTransform_Org },
			{ &g_CVisual_CollectOcclusion_Org },
			{ &g_COcclusionContext_Destructor_Org },

			{ &g_COcclusionContext_IsOccluded_Org },
			{ &g_CTreeDirty_GetOptimizedRect_Org },
			{ &g_CDrawingContext_DrawVisualTree_Org },
		}
	);

	if (g_CColorBrush_AddOcclusionInformation_Org)
	{
		HookHelper::GetCurrentHookTransaction().Apply(g_CColorBrush_AddOcclusionInformation_Hook);
	}

}

void GlassIntegrity::Cleanup()
{
	g_COcclusionContext_OcclusionPatchCount = 0;
	g_lastCollectedOcclusionRectangle = {};
	CArrayBasedGlassCoverageSet::RemoveAll();
	g_glassVisualSet.clear();
	g_glassStatusByGeometry.clear();
	g_shrunkCoverageSetMap.clear();
	g_safetyZonePool.Cleanup(std::chrono::seconds{ 0 });
}
