        AREA    |.text|, CODE, READONLY

        IMPORT  MySetMargin_Impl
        EXPORT  MySetMargin

; uDWM 26100.1 ARM64 keeps private state live across SetMargin. At RVA 0x33298
; the caller retains the right/top/bottom margins in W6/W7/W15, the window in
; X12 and its data in X14. W6 feeds the new inside right margin at 0x3331C.
; The second call at 0x3332C also needs W11 (the first change flag) and X12.
; Save these across the entire C++ dispatch, including rundown. W0 must remain
; the bool result, not the incoming destination pointer.
MySetMargin
        STP     X29, X30, [SP, #-64]!
        MOV     X29, SP
        STP     X6, X7, [SP, #16]
        STP     X11, X12, [SP, #32]
        STP     X14, X15, [SP, #48]

        BL      MySetMargin_Impl

        LDP     X14, X15, [SP, #48]
        LDP     X11, X12, [SP, #32]
        LDP     X6, X7, [SP, #16]
        LDP     X29, X30, [SP], #64
        RET

        END
