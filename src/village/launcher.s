.syntax unified
.section .data.cart, "aw"
.balign 4
.global cartridge
cartridge:
.ascii "FEZ-DS-ROM-FILE-INDEX-v1"
.space 48

@ Stage contains only the fallback font on cold start.
@ The front end reuses it as soon as the first splash is decompressed.
.section .startup, "a"
.balign 512
.global stage
stage:
.incbin "build/campaign/loading.bin"
.set font_size, (.-stage+511)&-512
.balign 512
.if font_size > 308*1024
.error "Fallback font exceeds Stage"
.endif

@ The launcher reads the eighth bank here.
@ Nothing in this arena needs to be loaded or cleared before the first frame.
.section .reserve, "aw", %nobits
.balign 512
.space 308*1024-font_size
.global world_data
world_data:
.space world_bytes
.balign 512
.global world_end
world_end:
