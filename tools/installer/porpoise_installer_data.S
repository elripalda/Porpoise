/* The notification's icon, as it is.
 * SPDX-License-Identifier: GPL-3.0-or-later */
    .section .rodata
    .globl g_icon, g_icon_end
    .balign 16
g_icon:
    .incbin INSTALLER_ICON
g_icon_end:
    .byte 0
    .section .note.GNU-stack,"",@progbits
