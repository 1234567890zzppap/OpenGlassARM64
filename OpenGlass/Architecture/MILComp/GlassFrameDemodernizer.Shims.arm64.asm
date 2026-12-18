        AREA    |.text|, CODE, READONLY

        IMPORT  MySetMargin_Impl
        EXPORT  MySetMargin

; 28000.1450 reuses the window in X11 and four margins in W6/W7/W14/W15
; after the first call, then combines W12 with the second result in W0.
; 28000.3365-3779 instead use X6 and W7/W15/W14/W13, then W12.
; Preserve both sets across replacement and rundown, never restoring W0.
MySetMargin
        STP     X29, X30, [SP, #-80]!
        MOV     X29, SP
        STP     X6, X7, [SP, #16]
        STP     X11, X12, [SP, #32]
        STP     X14, X15, [SP, #48]

        STR     X13, [SP, #64]
        BL      MySetMargin_Impl
        LDR     X13, [SP, #64]

        LDP     X14, X15, [SP, #48]
        LDP     X11, X12, [SP, #32]
        LDP     X6, X7, [SP, #16]
        LDP     X29, X30, [SP], #80
        RET

        END
