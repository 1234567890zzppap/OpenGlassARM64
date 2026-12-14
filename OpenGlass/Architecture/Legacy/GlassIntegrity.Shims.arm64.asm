        AREA    |.text|, CODE, READONLY

        IMPORT  MyCArrayBasedCoverageSet_IsCovered_Pre_26100_Impl
        EXPORT  MyCArrayBasedCoverageSet_IsCovered_Pre_26100_Dispatch

; ARM64 dwmcore 22621.7517: DiscardIfOccluded calls IsCovered at RVA 0x4F2E0.
; The native leaf preserves X6 (drawing context), X14 (rectangle) and S26/S28
; (left/right). The covered path reuses all four to round the rectangle and
; access the device. Protect them across the replacement AND rundown release;
; W0 is the coverage result and must not be restored.
MyCArrayBasedCoverageSet_IsCovered_Pre_26100_Dispatch
        STP     X29, X30, [SP, #-48]!
        MOV     X29, SP
        STP     X6, X14, [SP, #16]
        STP     S26, S28, [SP, #32]

        BL      MyCArrayBasedCoverageSet_IsCovered_Pre_26100_Impl

        LDP     S26, S28, [SP, #32]
        LDP     X6, X14, [SP, #16]
        LDP     X29, X30, [SP], #48
        RET

        END
