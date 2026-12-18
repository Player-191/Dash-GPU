; Dash-GPU v0.8 demo shader program
; ---- vertex shader (entry 0): MVP matrix in u4..u19, light in R12 ----
mul r8, r0, u4
mad r8, r1, u5, r8
mad r8, r2, u6, r8
mad r8, r3, u7, r8
mul r9, r0, u8
mad r9, r1, u9, r9
mad r9, r2, u10, r9
mad r9, r3, u11, r9
mul r10, r0, u12
mad r10, r1, u13, r10
mad r10, r2, u14, r10
mad r10, r3, u15, r10
mul r11, r0, u16
mad r11, r1, u17, r11
mad r11, r2, u18, r11
mad r11, r3, u19, r11
mul r12, r2, u1
sub r12, u0, r12
max r12, r12, u2
min r12, r12, u0
halt
; ---- pad to entry 32 ----
nop
nop
nop
nop
nop
nop
nop
nop
nop
nop
nop
; ---- fragment pass-through (entry 32) ----
mov r8, r1
mov r9, r2
mov r10, r3
halt
; ---- fragment tint 0.5 (entry 36) ----
mul r8, r1, u3
mul r9, r2, u3
mul r10, r3, u3
halt
; ---- fragment invert (entry 40) ----
sub r8, u0, r1
sub r9, u0, r2
sub r10, u0, r3
halt
