/* Opt-in descriptor, at image + 0xf00. These fields describe the app's own
 * CRT only. The Resident never calls the function pointer across images. */
.syntax unified
.section .ch_app_abi, "a", %progbits
.p2align 2
.word 0x414c4843
.word 0x31494241
.word 1
.word 32
.word 5 /* MENU | OWNER_HANDOFF */
.word ch_application_menu_entry
.word 0
.word 0
