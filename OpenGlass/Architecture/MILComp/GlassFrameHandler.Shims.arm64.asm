        AREA    |.text|, CODE, READONLY

        IMPORT  MyCLegacyNonClientBackground_HasSomethingToRender_Impl
        EXPORT  MyCLegacyNonClientBackground_HasSomethingToRender

; ARM64 28000.1450-3779: CloneVisualTreeForLivePreview passes X10 in X0,
; then updates the background flag through X10 after testing the W0 result.
; The native leaf leaves X10 intact; the effect map lookup can leave a node
; there instead. Preserve X10 across both the replacement and hook rundown.
MyCLegacyNonClientBackground_HasSomethingToRender
        STP     X29, X30, [SP, #-32]!
        MOV     X29, SP

        STR     X10, [SP, #16]
        BL      MyCLegacyNonClientBackground_HasSomethingToRender_Impl
        LDR     X10, [SP, #16]

        LDP     X29, X30, [SP], #32
        RET

        END
