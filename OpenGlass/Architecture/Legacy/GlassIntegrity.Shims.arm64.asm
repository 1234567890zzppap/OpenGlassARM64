        AREA    |.text|, CODE, READONLY

        IMPORT  MyCArrayBasedCoverageSet_IsCovered_Pre_26100_Impl
        EXPORT  MyCArrayBasedCoverageSet_IsCovered_Pre_26100_Dispatch

; On ARM64 22000, DrawVisualTree reuses all four sides in S24/S27/S28/S29
; after IsCovered. On 22621, DiscardIfOccluded reuses X6 (drawing context),
; X14 (rectangle) and S26/S28 (left/right). Preserve the union across the
; replacement and rundown release. W0 is the result and must not be restored.
MyCArrayBasedCoverageSet_IsCovered_Pre_26100_Dispatch
        STP     X29, X30, [SP, #-64]!
        MOV     X29, SP
        STP     X6, X14, [SP, #16]
        STP     S26, S28, [SP, #32]
        STP     S24, S27, [SP, #40]
        STR     S29, [SP, #48]

        BL      MyCArrayBasedCoverageSet_IsCovered_Pre_26100_Impl

        LDR     S29, [SP, #48]
        LDP     S24, S27, [SP, #40]
        LDP     S26, S28, [SP, #32]
        LDP     X6, X14, [SP, #16]
        LDP     X29, X30, [SP], #64
        RET

        END
