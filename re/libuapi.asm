
re/libuapi.so:     file format elf32-littlearm


Disassembly of section .init:

00000f88 <_init>:
 f88:	push	{r0, lr}
 f8c:	pop	{r0, lr}
 f90:	bx	lr

Disassembly of section .plt:

00000f94 <ioctl@plt-0x14>:
     f94:	push	{lr}		@ (str lr, [sp, #-4]!)
     f98:	ldr	lr, [pc, #4]	@ fa4 <_init+0x1c>
     f9c:	add	lr, pc, lr
     fa0:	ldr	pc, [lr, #8]!
     fa4:	andeq	r2, r1, r8, ror pc

00000fa8 <ioctl@plt>:
     fa8:	add	ip, pc, #0, 12
     fac:	add	ip, ip, #73728	@ 0x12000
     fb0:	ldr	pc, [ip, #3960]!	@ 0xf78

00000fb4 <strerror@plt>:
     fb4:	add	ip, pc, #0, 12
     fb8:	add	ip, ip, #73728	@ 0x12000
     fbc:	ldr	pc, [ip, #3952]!	@ 0xf70

00000fc0 <munmap@plt>:
     fc0:	add	ip, pc, #0, 12
     fc4:	add	ip, ip, #73728	@ 0x12000
     fc8:	ldr	pc, [ip, #3944]!	@ 0xf68

00000fcc <LayerRequest@plt>:
     fcc:	add	ip, pc, #0, 12
     fd0:	add	ip, ip, #73728	@ 0x12000
     fd4:	ldr	pc, [ip, #3936]!	@ 0xf60

00000fd8 <nv_rotage270@plt>:
     fd8:	add	ip, pc, #0, 12
     fdc:	add	ip, ip, #73728	@ 0x12000
     fe0:	ldr	pc, [ip, #3928]!	@ 0xf58

00000fe4 <getenv@plt>:
     fe4:	add	ip, pc, #0, 12
     fe8:	add	ip, ip, #73728	@ 0x12000
     fec:	ldr	pc, [ip, #3920]!	@ 0xf50

00000ff0 <memcpy@plt>:
     ff0:	add	ip, pc, #0, 12
     ff4:	add	ip, ip, #73728	@ 0x12000
     ff8:	ldr	pc, [ip, #3912]!	@ 0xf48

00000ffc <puts@plt>:
     ffc:	add	ip, pc, #0, 12
    1000:	add	ip, ip, #73728	@ 0x12000
    1004:	ldr	pc, [ip, #3904]!	@ 0xf40

00001008 <__cxa_finalize@plt>:
    1008:	add	ip, pc, #0, 12
    100c:	add	ip, ip, #73728	@ 0x12000
    1010:	ldr	pc, [ip, #3896]!	@ 0xf38

00001014 <malloc@plt>:
    1014:	add	ip, pc, #0, 12
    1018:	add	ip, ip, #73728	@ 0x12000
    101c:	ldr	pc, [ip, #3888]!	@ 0xf30

00001020 <mmap@plt>:
    1020:	add	ip, pc, #0, 12
    1024:	add	ip, ip, #73728	@ 0x12000
    1028:	ldr	pc, [ip, #3880]!	@ 0xf28

0000102c <LayerClose@plt>:
    102c:	add	ip, pc, #0, 12
    1030:	add	ip, ip, #73728	@ 0x12000
    1034:	ldr	pc, [ip, #3872]!	@ 0xf20

00001038 <fprintf@plt>:
    1038:	add	ip, pc, #0, 12
    103c:	add	ip, ip, #73728	@ 0x12000
    1040:	ldr	pc, [ip, #3864]!	@ 0xf18

00001044 <__deregister_frame_info@plt>:
    1044:	add	ip, pc, #0, 12
    1048:	add	ip, ip, #73728	@ 0x12000
    104c:	ldr	pc, [ip, #3856]!	@ 0xf10

00001050 <GetMemAdapterOpsS@plt>:
    1050:	add	ip, pc, #0, 12
    1054:	add	ip, ip, #73728	@ 0x12000
    1058:	ldr	pc, [ip, #3848]!	@ 0xf08

0000105c <LayerRelease@plt>:
    105c:	add	ip, pc, #0, 12
    1060:	add	ip, ip, #73728	@ 0x12000
    1064:	ldr	pc, [ip, #3840]!	@ 0xf00

00001068 <memset@plt>:
    1068:	add	ip, pc, #0, 12
    106c:	add	ip, ip, #73728	@ 0x12000
    1070:	ldr	pc, [ip, #3832]!	@ 0xef8

00001074 <strcmp@plt>:
    1074:	add	ip, pc, #0, 12
    1078:	add	ip, ip, #73728	@ 0x12000
    107c:	ldr	pc, [ip, #3824]!	@ 0xef0

00001080 <pthread_mutex_unlock@plt>:
    1080:	add	ip, pc, #0, 12
    1084:	add	ip, ip, #73728	@ 0x12000
    1088:	ldr	pc, [ip, #3816]!	@ 0xee8

0000108c <pthread_mutex_lock@plt>:
    108c:	add	ip, pc, #0, 12
    1090:	add	ip, ip, #73728	@ 0x12000
    1094:	ldr	pc, [ip, #3808]!	@ 0xee0

00001098 <__errno_location@plt>:
    1098:	add	ip, pc, #0, 12
    109c:	add	ip, ip, #73728	@ 0x12000
    10a0:	ldr	pc, [ip, #3800]!	@ 0xed8

000010a4 <nv_rotage90@plt>:
    10a4:	add	ip, pc, #0, 12
    10a8:	add	ip, ip, #73728	@ 0x12000
    10ac:	ldr	pc, [ip, #3792]!	@ 0xed0

000010b0 <open@plt>:
    10b0:	add	ip, pc, #0, 12
    10b4:	add	ip, ip, #73728	@ 0x12000
    10b8:	ldr	pc, [ip, #3784]!	@ 0xec8

000010bc <fputs@plt>:
    10bc:	add	ip, pc, #0, 12
    10c0:	add	ip, ip, #73728	@ 0x12000
    10c4:	ldr	pc, [ip, #3776]!	@ 0xec0

000010c8 <__register_frame_info@plt>:
    10c8:	add	ip, pc, #0, 12
    10cc:	add	ip, ip, #73728	@ 0x12000
    10d0:	ldr	pc, [ip, #3768]!	@ 0xeb8

000010d4 <close@plt>:
    10d4:	add	ip, pc, #0, 12
    10d8:	add	ip, ip, #73728	@ 0x12000
    10dc:	ldr	pc, [ip, #3760]!	@ 0xeb0

000010e0 <free@plt>:
    10e0:	add	ip, pc, #0, 12
    10e4:	add	ip, ip, #73728	@ 0x12000
    10e8:	ldr	pc, [ip, #3752]!	@ 0xea8

Disassembly of section .text:

000010ec <sunxi_ion_alloc_shutdown-0x198>:
    10ec:	ldr	r3, [pc, #72]	@ 113c <free@plt+0x5c>
    10f0:	ldr	r0, [pc, #72]	@ 1140 <free@plt+0x60>
    10f4:	add	r3, pc, r3
    10f8:	add	r0, pc, r0
    10fc:	add	r3, r3, #3
    1100:	sub	r3, r3, r0
    1104:	ldr	r2, [pc, #56]	@ 1144 <free@plt+0x64>
    1108:	cmp	r3, #6
    110c:	add	r2, pc, r2
    1110:	bxls	lr
    1114:	ldr	r3, [pc, #44]	@ 1148 <free@plt+0x68>
    1118:	sub	sp, sp, #8
    111c:	ldr	r3, [r2, r3]
    1120:	str	r3, [sp, #4]
    1124:	cmp	r3, #0
    1128:	beq	1134 <free@plt+0x54>
    112c:	add	sp, sp, #8
    1130:	bx	r3
    1134:	add	sp, sp, #8
    1138:	bx	lr
    113c:	andeq	r2, r1, r0, asr pc
    1140:	andeq	r2, r1, ip, asr #30
    1144:	andeq	r2, r1, r8, lsl #28
    1148:	strheq	r0, [r0], -r0	@ <UNPREDICTABLE>
    114c:	ldr	r0, [pc, #76]	@ 11a0 <free@plt+0xc0>
    1150:	ldr	r1, [pc, #76]	@ 11a4 <free@plt+0xc4>
    1154:	add	r0, pc, r0
    1158:	add	r1, pc, r1
    115c:	sub	r1, r1, r0
    1160:	ldr	r3, [pc, #64]	@ 11a8 <free@plt+0xc8>
    1164:	asr	r1, r1, #2
    1168:	add	r3, pc, r3
    116c:	add	r1, r1, r1, lsr #31
    1170:	asrs	r1, r1, #1
    1174:	bxeq	lr
    1178:	ldr	r2, [pc, #44]	@ 11ac <free@plt+0xcc>
    117c:	sub	sp, sp, #8
    1180:	ldr	r3, [r3, r2]
    1184:	str	r3, [sp, #4]
    1188:	cmp	r3, #0
    118c:	beq	1198 <free@plt+0xb8>
    1190:	add	sp, sp, #8
    1194:	bx	r3
    1198:	add	sp, sp, #8
    119c:	bx	lr
    11a0:	strdeq	r2, [r1], -r0
    11a4:	andeq	r2, r1, ip, ror #29
    11a8:	andeq	r2, r1, ip, lsr #27
    11ac:	andeq	r0, r0, r4, lsr #1
    11b0:	ldr	r3, [pc, #104]	@ 1220 <free@plt+0x140>
    11b4:	push	{r4, lr}
    11b8:	add	r3, pc, r3
    11bc:	ldr	r4, [pc, #96]	@ 1224 <free@plt+0x144>
    11c0:	ldrb	r3, [r3]
    11c4:	add	r4, pc, r4
    11c8:	cmp	r3, #0
    11cc:	popne	{r4, pc}
    11d0:	ldr	r3, [pc, #80]	@ 1228 <free@plt+0x148>
    11d4:	ldr	r3, [r4, r3]
    11d8:	cmp	r3, #0
    11dc:	beq	11ec <free@plt+0x10c>
    11e0:	ldr	r3, [pc, #68]	@ 122c <free@plt+0x14c>
    11e4:	ldr	r0, [pc, r3]
    11e8:	bl	1008 <__cxa_finalize@plt>
    11ec:	bl	10ec <free@plt+0xc>
    11f0:	ldr	r3, [pc, #56]	@ 1230 <free@plt+0x150>
    11f4:	ldr	r3, [r4, r3]
    11f8:	cmp	r3, #0
    11fc:	beq	120c <free@plt+0x12c>
    1200:	ldr	r0, [pc, #44]	@ 1234 <free@plt+0x154>
    1204:	add	r0, pc, r0
    1208:	bl	1044 <__deregister_frame_info@plt>
    120c:	ldr	r3, [pc, #36]	@ 1238 <free@plt+0x158>
    1210:	mov	r2, #1
    1214:	add	r3, pc, r3
    1218:	strb	r2, [r3]
    121c:	pop	{r4, pc}
    1220:	andeq	r2, r1, ip, lsl #29
    1224:	andeq	r2, r1, r0, asr sp
    1228:	muleq	r0, r0, r0
    122c:	andeq	r2, r1, r4, lsl lr
    1230:	muleq	r0, ip, r0
    1234:	andeq	r2, r0, ip, lsr r2
    1238:	andeq	r2, r1, r0, lsr lr
    123c:	ldr	r3, [pc, #48]	@ 1274 <free@plt+0x194>
    1240:	ldr	r2, [pc, #48]	@ 1278 <free@plt+0x198>
    1244:	add	r3, pc, r3
    1248:	ldr	r3, [r3, r2]
    124c:	cmp	r3, #0
    1250:	beq	1270 <free@plt+0x190>
    1254:	ldr	r1, [pc, #32]	@ 127c <free@plt+0x19c>
    1258:	ldr	r0, [pc, #32]	@ 1280 <free@plt+0x1a0>
    125c:	push	{r4, lr}
    1260:	add	r1, pc, r1
    1264:	add	r0, pc, r0
    1268:	bl	10c8 <__register_frame_info@plt>
    126c:	pop	{r4, lr}
    1270:	b	114c <free@plt+0x6c>
    1274:	ldrdeq	r2, [r1], -r0
    1278:	ldrdeq	r0, [r0], -ip
    127c:	andeq	r2, r1, r8, ror #27
    1280:	ldrdeq	r2, [r0], -ip

00001284 <sunxi_ion_alloc_shutdown>:
    1284:	mvn	r0, #0
    1288:	bx	lr

0000128c <sunxi_ion_alloc_memset>:
    128c:	push	{r4, lr}
    1290:	bl	1068 <memset@plt>
    1294:	mvn	r0, #0
    1298:	pop	{r4, pc}

0000129c <sunxi_ion_alloc_vir2phy_cpu>:
    129c:	push	{r0, r1, r2, r4, r5, lr}
    12a0:	subs	r4, r0, #0
    12a4:	ldr	r5, [pc, #156]	@ 1348 <sunxi_ion_alloc_vir2phy_cpu+0xac>
    12a8:	add	r5, pc, r5
    12ac:	beq	1334 <sunxi_ion_alloc_vir2phy_cpu+0x98>
    12b0:	ldr	r3, [pc, #148]	@ 134c <sunxi_ion_alloc_vir2phy_cpu+0xb0>
    12b4:	ldr	r3, [r5, r3]
    12b8:	str	r3, [sp, #4]
    12bc:	mov	r0, r3
    12c0:	bl	108c <pthread_mutex_lock@plt>
    12c4:	ldr	r3, [pc, #132]	@ 1350 <sunxi_ion_alloc_vir2phy_cpu+0xb4>
    12c8:	ldr	r3, [r5, r3]
    12cc:	ldr	r2, [r3]
    12d0:	ldr	r3, [r2, #8]!
    12d4:	cmp	r3, r2
    12d8:	ldr	ip, [r3]
    12dc:	bne	1304 <sunxi_ion_alloc_vir2phy_cpu+0x68>
    12e0:	ldr	r3, [pc, #108]	@ 1354 <sunxi_ion_alloc_vir2phy_cpu+0xb8>
    12e4:	mov	r2, r4
    12e8:	ldr	r1, [pc, #104]	@ 1358 <sunxi_ion_alloc_vir2phy_cpu+0xbc>
    12ec:	mov	r4, #0
    12f0:	ldr	r3, [r5, r3]
    12f4:	add	r1, pc, r1
    12f8:	ldr	r0, [r3]
    12fc:	bl	1038 <fprintf@plt>
    1300:	b	132c <sunxi_ion_alloc_vir2phy_cpu+0x90>
    1304:	ldr	r1, [r3, #12]
    1308:	cmp	r4, r1
    130c:	bcc	1340 <sunxi_ion_alloc_vir2phy_cpu+0xa4>
    1310:	ldr	r0, [r3, #16]
    1314:	add	r0, r1, r0
    1318:	cmp	r4, r0
    131c:	bcs	1340 <sunxi_ion_alloc_vir2phy_cpu+0xa4>
    1320:	ldr	r3, [r3, #8]
    1324:	sub	r3, r3, r1
    1328:	add	r4, r4, r3
    132c:	ldr	r0, [sp, #4]
    1330:	bl	1080 <pthread_mutex_unlock@plt>
    1334:	mov	r0, r4
    1338:	add	sp, sp, #12
    133c:	pop	{r4, r5, pc}
    1340:	mov	r3, ip
    1344:	b	12d4 <sunxi_ion_alloc_vir2phy_cpu+0x38>
    1348:	andeq	r2, r1, ip, ror #24
    134c:	andeq	r0, r0, r8, lsr #1
    1350:	andeq	r0, r0, r8, asr #1
    1354:	andeq	r0, r0, ip, asr #1
    1358:	ldrdeq	r1, [r0], -r0

0000135c <sunxi_ion_alloc_open>:
    135c:	push	{r0, r1, r2, r4, r5, r6, r7, r8, r9, lr}
    1360:	ldr	r5, [pc, #412]	@ 1504 <sunxi_ion_alloc_open+0x1a8>
    1364:	ldr	r3, [pc, #412]	@ 1508 <sunxi_ion_alloc_open+0x1ac>
    1368:	add	r5, pc, r5
    136c:	ldr	r3, [r5, r3]
    1370:	str	r3, [sp, #4]
    1374:	mov	r0, r3
    1378:	bl	108c <pthread_mutex_lock@plt>
    137c:	ldr	r3, [pc, #392]	@ 150c <sunxi_ion_alloc_open+0x1b0>
    1380:	ldr	r4, [r5, r3]
    1384:	ldr	r7, [r4]
    1388:	cmp	r7, #0
    138c:	bne	14e0 <sunxi_ion_alloc_open+0x184>
    1390:	mov	r0, #20
    1394:	bl	1014 <malloc@plt>
    1398:	str	r0, [r4]
    139c:	cmp	r0, #0
    13a0:	mov	r6, r0
    13a4:	bne	1438 <sunxi_ion_alloc_open+0xdc>
    13a8:	ldr	r3, [pc, #352]	@ 1510 <sunxi_ion_alloc_open+0x1b4>
    13ac:	ldr	r0, [pc, #352]	@ 1514 <sunxi_ion_alloc_open+0x1b8>
    13b0:	ldr	r3, [r5, r3]
    13b4:	add	r0, pc, r0
    13b8:	ldr	r1, [r3]
    13bc:	bl	10bc <fputs@plt>
    13c0:	ldr	r3, [r4]
    13c4:	cmp	r3, #0
    13c8:	beq	13e8 <sunxi_ion_alloc_open+0x8c>
    13cc:	ldr	r0, [r3]
    13d0:	cmp	r0, #0
    13d4:	ble	13e8 <sunxi_ion_alloc_open+0x8c>
    13d8:	bl	10d4 <close@plt>
    13dc:	ldr	r3, [r4]
    13e0:	mov	r2, #0
    13e4:	str	r2, [r3]
    13e8:	ldr	r3, [r4]
    13ec:	cmp	r3, #0
    13f0:	beq	1410 <sunxi_ion_alloc_open+0xb4>
    13f4:	ldr	r0, [r3, #4]
    13f8:	cmp	r0, #0
    13fc:	ble	1410 <sunxi_ion_alloc_open+0xb4>
    1400:	bl	10d4 <close@plt>
    1404:	ldr	r3, [r4]
    1408:	mov	r2, #0
    140c:	str	r2, [r3, #4]
    1410:	ldr	r0, [r4]
    1414:	cmp	r0, #0
    1418:	beq	1428 <sunxi_ion_alloc_open+0xcc>
    141c:	bl	10e0 <free@plt>
    1420:	mov	r3, #0
    1424:	str	r3, [r4]
    1428:	ldr	r0, [sp, #4]
    142c:	bl	1080 <pthread_mutex_unlock@plt>
    1430:	mvn	r0, #0
    1434:	b	14fc <sunxi_ion_alloc_open+0x1a0>
    1438:	vmov.i32	q8, #0	@ 0x00000000
    143c:	ldr	r9, [pc, #212]	@ 1518 <sunxi_ion_alloc_open+0x1bc>
    1440:	mov	r2, r7
    1444:	mov	r1, r7
    1448:	add	r9, pc, r9
    144c:	vst1.8	{d16-d17}, [r0 :64]
    1450:	vstr	d16, [r0, #12]
    1454:	mov	r0, r9
    1458:	bl	10b0 <open@plt>
    145c:	ldr	r8, [r4]
    1460:	str	r0, [r6]
    1464:	ldr	r3, [r8]
    1468:	cmp	r3, #0
    146c:	bgt	1490 <sunxi_ion_alloc_open+0x134>
    1470:	ldr	r3, [pc, #152]	@ 1510 <sunxi_ion_alloc_open+0x1b4>
    1474:	mov	r2, r9
    1478:	ldr	r1, [pc, #156]	@ 151c <sunxi_ion_alloc_open+0x1c0>
    147c:	ldr	r3, [r5, r3]
    1480:	add	r1, pc, r1
    1484:	ldr	r0, [r3]
    1488:	bl	1038 <fprintf@plt>
    148c:	b	13c0 <sunxi_ion_alloc_open+0x64>
    1490:	ldr	r6, [pc, #136]	@ 1520 <sunxi_ion_alloc_open+0x1c4>
    1494:	mov	r2, r7
    1498:	mov	r1, r7
    149c:	add	r6, pc, r6
    14a0:	mov	r0, r6
    14a4:	bl	10b0 <open@plt>
    14a8:	ldr	r3, [r4]
    14ac:	str	r0, [r8, #4]
    14b0:	ldr	r2, [r3, #4]
    14b4:	cmp	r2, #0
    14b8:	addgt	r2, r3, #8
    14bc:	strgt	r2, [r3, #8]
    14c0:	strgt	r2, [r3, #12]
    14c4:	bgt	14e0 <sunxi_ion_alloc_open+0x184>
    14c8:	ldr	r3, [pc, #64]	@ 1510 <sunxi_ion_alloc_open+0x1b4>
    14cc:	mov	r2, r6
    14d0:	ldr	r1, [pc, #76]	@ 1524 <sunxi_ion_alloc_open+0x1c8>
    14d4:	ldr	r3, [r5, r3]
    14d8:	add	r1, pc, r1
    14dc:	b	1484 <sunxi_ion_alloc_open+0x128>
    14e0:	ldr	r2, [r4]
    14e4:	ldr	r0, [sp, #4]
    14e8:	ldr	r3, [r2, #16]
    14ec:	add	r3, r3, #1
    14f0:	str	r3, [r2, #16]
    14f4:	bl	1080 <pthread_mutex_unlock@plt>
    14f8:	mov	r0, #0
    14fc:	add	sp, sp, #12
    1500:	pop	{r4, r5, r6, r7, r8, r9, pc}
    1504:	andeq	r2, r1, ip, lsr #23
    1508:	andeq	r0, r0, r8, lsr #1
    150c:	andeq	r0, r0, r8, asr #1
    1510:	andeq	r0, r0, ip, asr #1
    1514:	andeq	r1, r0, r5, asr #26
    1518:	ldrdeq	r1, [r0], -lr
    151c:	andeq	r1, r0, pc, lsr #25
    1520:	andeq	r1, r0, r4, lsr #25
    1524:	andeq	r1, r0, r7, asr ip

00001528 <sunxi_ion_alloc_palloc>:
    1528:	push	{r4, r5, r6, r7, r8, r9, lr}
    152c:	sub	sp, sp, #68	@ 0x44
    1530:	ldr	r5, [pc, #724]	@ 180c <sunxi_ion_alloc_palloc+0x2e4>
    1534:	mov	r8, r0
    1538:	ldr	r3, [pc, #720]	@ 1810 <sunxi_ion_alloc_palloc+0x2e8>
    153c:	add	r5, pc, r5
    1540:	ldr	r3, [r5, r3]
    1544:	str	r3, [sp, #20]
    1548:	mov	r0, r3
    154c:	bl	108c <pthread_mutex_lock@plt>
    1550:	ldr	r3, [pc, #700]	@ 1814 <sunxi_ion_alloc_palloc+0x2ec>
    1554:	ldr	r6, [r5, r3]
    1558:	ldr	r4, [r6]
    155c:	cmp	r4, #0
    1560:	bne	1590 <sunxi_ion_alloc_palloc+0x68>
    1564:	ldr	r3, [pc, #684]	@ 1818 <sunxi_ion_alloc_palloc+0x2f0>
    1568:	ldr	r0, [pc, #684]	@ 181c <sunxi_ion_alloc_palloc+0x2f4>
    156c:	ldr	r3, [r5, r3]
    1570:	add	r0, pc, r0
    1574:	ldr	r1, [r3]
    1578:	bl	10bc <fputs@plt>
    157c:	ldr	r0, [sp, #20]
    1580:	bl	1080 <pthread_mutex_unlock@plt>
    1584:	mov	r0, r4
    1588:	add	sp, sp, #68	@ 0x44
    158c:	pop	{r4, r5, r6, r7, r8, r9, pc}
    1590:	cmp	r8, #0
    1594:	bgt	15b8 <sunxi_ion_alloc_palloc+0x90>
    1598:	ldr	r3, [pc, #632]	@ 1818 <sunxi_ion_alloc_palloc+0x2f0>
    159c:	ldr	r0, [pc, #636]	@ 1820 <sunxi_ion_alloc_palloc+0x2f8>
    15a0:	ldr	r3, [r5, r3]
    15a4:	add	r0, pc, r0
    15a8:	ldr	r1, [r3]
    15ac:	bl	10bc <fputs@plt>
    15b0:	mov	r4, #0
    15b4:	b	157c <sunxi_ion_alloc_palloc+0x54>
    15b8:	ldr	r0, [pc, #612]	@ 1824 <sunxi_ion_alloc_palloc+0x2fc>
    15bc:	mov	r3, #4096	@ 0x1000
    15c0:	str	r3, [sp, #48]	@ 0x30
    15c4:	mov	r3, #5
    15c8:	add	r0, pc, r0
    15cc:	str	r8, [sp, #44]	@ 0x2c
    15d0:	str	r3, [sp, #52]	@ 0x34
    15d4:	bl	fe4 <getenv@plt>
    15d8:	cmp	r0, #0
    15dc:	beq	15f4 <sunxi_ion_alloc_palloc+0xcc>
    15e0:	ldr	r1, [pc, #576]	@ 1828 <sunxi_ion_alloc_palloc+0x300>
    15e4:	add	r1, pc, r1
    15e8:	bl	1074 <strcmp@plt>
    15ec:	cmp	r0, #0
    15f0:	beq	15fc <sunxi_ion_alloc_palloc+0xd4>
    15f4:	mov	r3, #3
    15f8:	str	r3, [sp, #56]	@ 0x38
    15fc:	ldr	r3, [r6]
    1600:	add	r2, sp, #44	@ 0x2c
    1604:	ldr	r1, [pc, #544]	@ 182c <sunxi_ion_alloc_palloc+0x304>
    1608:	ldr	r0, [r3]
    160c:	bl	fa8 <ioctl@plt>
    1610:	subs	r4, r0, #0
    1614:	beq	1630 <sunxi_ion_alloc_palloc+0x108>
    1618:	ldr	r3, [pc, #504]	@ 1818 <sunxi_ion_alloc_palloc+0x2f0>
    161c:	ldr	r0, [pc, #524]	@ 1830 <sunxi_ion_alloc_palloc+0x308>
    1620:	ldr	r3, [r5, r3]
    1624:	add	r0, pc, r0
    1628:	ldr	r1, [r3]
    162c:	b	15ac <sunxi_ion_alloc_palloc+0x84>
    1630:	ldr	r3, [sp, #60]	@ 0x3c
    1634:	add	r2, sp, #64	@ 0x40
    1638:	ldr	r1, [pc, #500]	@ 1834 <sunxi_ion_alloc_palloc+0x30c>
    163c:	str	r3, [r2, #-36]!	@ 0xffffffdc
    1640:	ldr	r3, [r6]
    1644:	ldr	r0, [r3]
    1648:	bl	fa8 <ioctl@plt>
    164c:	subs	r7, r0, #0
    1650:	beq	1678 <sunxi_ion_alloc_palloc+0x150>
    1654:	ldr	r3, [pc, #444]	@ 1818 <sunxi_ion_alloc_palloc+0x2f0>
    1658:	mov	r2, r7
    165c:	ldr	r1, [pc, #468]	@ 1838 <sunxi_ion_alloc_palloc+0x310>
    1660:	ldr	r0, [r5, r3]
    1664:	add	r1, pc, r1
    1668:	ldr	r3, [sp, #32]
    166c:	ldr	r0, [r0]
    1670:	bl	1038 <fprintf@plt>
    1674:	b	157c <sunxi_ion_alloc_palloc+0x54>
    1678:	vmov.i32	d16, #0	@ 0x00000000
    167c:	ldr	r3, [sp, #32]
    1680:	mov	r2, #3
    1684:	ldr	r1, [sp, #44]	@ 0x2c
    1688:	str	r3, [sp]
    168c:	mov	r3, #1
    1690:	vstr	d16, [sp, #8]
    1694:	bl	1020 <mmap@plt>
    1698:	cmn	r0, #1
    169c:	mov	r4, r0
    16a0:	bne	16c4 <sunxi_ion_alloc_palloc+0x19c>
    16a4:	ldr	r3, [pc, #364]	@ 1818 <sunxi_ion_alloc_palloc+0x2f0>
    16a8:	mov	r2, r0
    16ac:	ldr	r1, [pc, #392]	@ 183c <sunxi_ion_alloc_palloc+0x314>
    16b0:	ldr	r3, [r5, r3]
    16b4:	add	r1, pc, r1
    16b8:	ldr	r0, [r3]
    16bc:	bl	1038 <fprintf@plt>
    16c0:	b	15b0 <sunxi_ion_alloc_palloc+0x88>
    16c4:	vmov.i32	d16, #0	@ 0x00000000
    16c8:	ldr	r3, [sp, #32]
    16cc:	mov	r2, r7
    16d0:	movw	r1, #518	@ 0x206
    16d4:	vstr	d16, [sp, #36]	@ 0x24
    16d8:	str	r3, [sp, #36]	@ 0x24
    16dc:	ldr	r3, [r6]
    16e0:	ldr	r0, [r3, #4]
    16e4:	bl	fa8 <ioctl@plt>
    16e8:	subs	r9, r0, #0
    16ec:	beq	1708 <sunxi_ion_alloc_palloc+0x1e0>
    16f0:	ldr	r3, [pc, #288]	@ 1818 <sunxi_ion_alloc_palloc+0x2f0>
    16f4:	mov	r2, r9
    16f8:	ldr	r1, [pc, #320]	@ 1840 <sunxi_ion_alloc_palloc+0x318>
    16fc:	ldr	r3, [r5, r3]
    1700:	add	r1, pc, r1
    1704:	b	16b8 <sunxi_ion_alloc_palloc+0x190>
    1708:	ldr	r3, [r6]
    170c:	add	r2, sp, #36	@ 0x24
    1710:	movw	r1, #1282	@ 0x502
    1714:	ldr	r0, [r3, #4]
    1718:	bl	fa8 <ioctl@plt>
    171c:	subs	r2, r0, #0
    1720:	ldrne	r3, [pc, #240]	@ 1818 <sunxi_ion_alloc_palloc+0x2f0>
    1724:	ldrne	r1, [pc, #280]	@ 1844 <sunxi_ion_alloc_palloc+0x31c>
    1728:	ldrne	r3, [r5, r3]
    172c:	addne	r1, pc, r1
    1730:	bne	16b8 <sunxi_ion_alloc_palloc+0x190>
    1734:	ldr	r7, [sp, #40]	@ 0x28
    1738:	mov	r0, #36	@ 0x24
    173c:	bl	1014 <malloc@plt>
    1740:	cmp	r0, #0
    1744:	bne	17cc <sunxi_ion_alloc_palloc+0x2a4>
    1748:	ldr	r3, [pc, #200]	@ 1818 <sunxi_ion_alloc_palloc+0x2f0>
    174c:	ldr	r0, [pc, #244]	@ 1848 <sunxi_ion_alloc_palloc+0x320>
    1750:	ldr	r3, [r5, r3]
    1754:	add	r0, pc, r0
    1758:	ldr	r3, [r3]
    175c:	str	r3, [sp, #16]
    1760:	mov	r1, r3
    1764:	bl	10bc <fputs@plt>
    1768:	ldr	r1, [sp, #44]	@ 0x2c
    176c:	mov	r0, r4
    1770:	bl	fc0 <munmap@plt>
    1774:	subs	r2, r0, #0
    1778:	beq	178c <sunxi_ion_alloc_palloc+0x264>
    177c:	ldr	r1, [pc, #200]	@ 184c <sunxi_ion_alloc_palloc+0x324>
    1780:	ldr	r0, [sp, #16]
    1784:	add	r1, pc, r1
    1788:	bl	1038 <fprintf@plt>
    178c:	ldr	r0, [sp, #32]
    1790:	bl	10d4 <close@plt>
    1794:	ldr	r3, [sp, #60]	@ 0x3c
    1798:	add	r2, sp, #64	@ 0x40
    179c:	ldr	r1, [pc, #172]	@ 1850 <sunxi_ion_alloc_palloc+0x328>
    17a0:	str	r3, [r2, #-40]!	@ 0xffffffd8
    17a4:	ldr	r3, [r6]
    17a8:	ldr	r0, [r3]
    17ac:	bl	fa8 <ioctl@plt>
    17b0:	subs	r2, r0, #0
    17b4:	moveq	r4, r2
    17b8:	beq	157c <sunxi_ion_alloc_palloc+0x54>
    17bc:	ldr	r1, [pc, #144]	@ 1854 <sunxi_ion_alloc_palloc+0x32c>
    17c0:	ldr	r0, [sp, #16]
    17c4:	add	r1, pc, r1
    17c8:	b	16bc <sunxi_ion_alloc_palloc+0x194>
    17cc:	ldr	r3, [sp, #28]
    17d0:	str	r7, [r0, #8]
    17d4:	str	r3, [r0, #28]
    17d8:	ldr	r3, [sp, #32]
    17dc:	str	r4, [r0, #12]
    17e0:	str	r3, [r0, #32]
    17e4:	ldr	r3, [r6]
    17e8:	str	r4, [r0, #24]
    17ec:	ldr	r2, [r3, #12]
    17f0:	add	r3, r3, #8
    17f4:	str	r8, [r0, #16]
    17f8:	str	r0, [r3, #4]
    17fc:	str	r3, [r0]
    1800:	str	r2, [r0, #4]
    1804:	str	r0, [r2]
    1808:	b	157c <sunxi_ion_alloc_palloc+0x54>
    180c:	ldrdeq	r2, [r1], -r8
    1810:	andeq	r0, r0, r8, lsr #1
    1814:	andeq	r0, r0, r8, asr #1
    1818:	andeq	r0, r0, ip, asr #1
    181c:	andeq	r1, r0, r5, lsl #27
    1820:	andeq	r1, r0, fp, lsr #23
    1824:	muleq	r0, lr, fp
    1828:	andeq	r1, r0, pc, lsl #23
    182c:	andsgt	r4, r4, r0, lsl #18
    1830:	andeq	r1, r0, r1, asr fp
    1834:	andgt	r4, r8, r2, lsl #18
    1838:	andeq	r1, r0, r7, lsr #22
    183c:	andeq	r1, r0, r3, lsl #22
    1840:	andeq	r1, r0, sl, asr #21
    1844:			@ <UNDEFINED> instruction: 0x00001ab7
    1848:	andeq	r1, r0, ip, lsr #21
    184c:	muleq	r0, r7, sl
    1850:	andgt	r4, r4, r1, lsl #18
    1854:	andeq	r1, r0, ip, ror #20

00001858 <sunxi_ion_alloc_pfree>:
    1858:	push	{r4, r5, r6, r7, lr}
    185c:	subs	r7, r0, #0
    1860:	ldr	r5, [pc, #344]	@ 19c0 <sunxi_ion_alloc_pfree+0x168>
    1864:	sub	sp, sp, #28
    1868:	add	r5, pc, r5
    186c:	bne	1890 <sunxi_ion_alloc_pfree+0x38>
    1870:	ldr	r3, [pc, #332]	@ 19c4 <sunxi_ion_alloc_pfree+0x16c>
    1874:	ldr	r0, [pc, #332]	@ 19c8 <sunxi_ion_alloc_pfree+0x170>
    1878:	ldr	r3, [r5, r3]
    187c:	add	r0, pc, r0
    1880:	ldr	r1, [r3]
    1884:	bl	10bc <fputs@plt>
    1888:	add	sp, sp, #28
    188c:	pop	{r4, r5, r6, r7, pc}
    1890:	ldr	r3, [pc, #308]	@ 19cc <sunxi_ion_alloc_pfree+0x174>
    1894:	ldr	r3, [r5, r3]
    1898:	str	r3, [sp, #4]
    189c:	mov	r0, r3
    18a0:	bl	108c <pthread_mutex_lock@plt>
    18a4:	ldr	r3, [pc, #292]	@ 19d0 <sunxi_ion_alloc_pfree+0x178>
    18a8:	ldr	r6, [r5, r3]
    18ac:	ldr	r3, [r6]
    18b0:	cmp	r3, #0
    18b4:	ldrne	r4, [r3, #8]!
    18b8:	bne	1994 <sunxi_ion_alloc_pfree+0x13c>
    18bc:	ldr	r3, [pc, #256]	@ 19c4 <sunxi_ion_alloc_pfree+0x16c>
    18c0:	ldr	r0, [pc, #268]	@ 19d4 <sunxi_ion_alloc_pfree+0x17c>
    18c4:	ldr	r3, [r5, r3]
    18c8:	add	r0, pc, r0
    18cc:	ldr	r1, [r3]
    18d0:	b	1884 <sunxi_ion_alloc_pfree+0x2c>
    18d4:	ldr	r1, [r4, #12]
    18d8:	cmp	r7, r1
    18dc:	bne	1990 <sunxi_ion_alloc_pfree+0x138>
    18e0:	ldr	r1, [r4, #16]
    18e4:	ldr	r0, [r4, #24]
    18e8:	bl	fc0 <munmap@plt>
    18ec:	cmp	r0, #0
    18f0:	bge	1914 <sunxi_ion_alloc_pfree+0xbc>
    18f4:	ldr	r3, [pc, #200]	@ 19c4 <sunxi_ion_alloc_pfree+0x16c>
    18f8:	mov	r2, r7
    18fc:	ldr	r1, [pc, #212]	@ 19d8 <sunxi_ion_alloc_pfree+0x180>
    1900:	ldr	r0, [r5, r3]
    1904:	add	r1, pc, r1
    1908:	ldr	r3, [r4, #16]
    190c:	ldr	r0, [r0]
    1910:	bl	1038 <fprintf@plt>
    1914:	ldr	r3, [r6]
    1918:	mov	r2, #0
    191c:	movw	r1, #519	@ 0x207
    1920:	ldr	r0, [r3, #4]
    1924:	bl	fa8 <ioctl@plt>
    1928:	vmov.i32	d16, #0	@ 0x00000000
    192c:	ldr	r3, [r4, #32]
    1930:	add	r2, sp, #16
    1934:	movw	r1, #1283	@ 0x503
    1938:	vstr	d16, [sp, #16]
    193c:	str	r3, [sp, #16]
    1940:	ldr	r3, [r6]
    1944:	ldr	r0, [r3, #4]
    1948:	bl	fa8 <ioctl@plt>
    194c:	ldr	r0, [r4, #32]
    1950:	bl	10d4 <close@plt>
    1954:	ldr	r3, [r4, #28]
    1958:	add	r2, sp, #24
    195c:	ldr	r1, [pc, #120]	@ 19dc <sunxi_ion_alloc_pfree+0x184>
    1960:	str	r3, [r2, #-12]!
    1964:	ldr	r3, [r6]
    1968:	ldr	r0, [r3]
    196c:	bl	fa8 <ioctl@plt>
    1970:	ldm	r4, {r2, r3}
    1974:	mov	r0, r4
    1978:	str	r3, [r2, #4]
    197c:	str	r2, [r3]
    1980:	bl	10e0 <free@plt>
    1984:	ldr	r0, [sp, #4]
    1988:	bl	1080 <pthread_mutex_unlock@plt>
    198c:	b	1888 <sunxi_ion_alloc_pfree+0x30>
    1990:	mov	r4, r2
    1994:	cmp	r4, r3
    1998:	ldr	r2, [r4]
    199c:	bne	18d4 <sunxi_ion_alloc_pfree+0x7c>
    19a0:	ldr	r3, [pc, #28]	@ 19c4 <sunxi_ion_alloc_pfree+0x16c>
    19a4:	mov	r2, r7
    19a8:	ldr	r1, [pc, #48]	@ 19e0 <sunxi_ion_alloc_pfree+0x188>
    19ac:	ldr	r3, [r5, r3]
    19b0:	add	r1, pc, r1
    19b4:	ldr	r0, [r3]
    19b8:	bl	1038 <fprintf@plt>
    19bc:	b	1984 <sunxi_ion_alloc_pfree+0x12c>
    19c0:	andeq	r2, r1, ip, lsr #13
    19c4:	andeq	r0, r0, ip, asr #1
    19c8:	andeq	r1, r0, pc, asr #19
    19cc:	andeq	r0, r0, r8, lsr #1
    19d0:	andeq	r0, r0, r8, asr #1
    19d4:	muleq	r0, lr, r9
    19d8:	andeq	r1, r0, pc, lsl #19
    19dc:	andgt	r4, r4, r1, lsl #18
    19e0:	andeq	r1, r0, r2, lsl #18

000019e4 <sunxi_ion_alloc_alloc_drm>:
    19e4:	push	{r4, r5, r6, r7, r8, r9, lr}
    19e8:	sub	sp, sp, #84	@ 0x54
    19ec:	ldr	r5, [pc, #632]	@ 1c6c <sunxi_ion_alloc_alloc_drm+0x288>
    19f0:	mov	r7, r0
    19f4:	ldr	r3, [pc, #628]	@ 1c70 <sunxi_ion_alloc_alloc_drm+0x28c>
    19f8:	add	r5, pc, r5
    19fc:	ldr	r3, [r5, r3]
    1a00:	str	r3, [sp, #20]
    1a04:	mov	r0, r3
    1a08:	bl	108c <pthread_mutex_lock@plt>
    1a0c:	ldr	r3, [pc, #608]	@ 1c74 <sunxi_ion_alloc_alloc_drm+0x290>
    1a10:	ldr	r6, [r5, r3]
    1a14:	ldr	r4, [r6]
    1a18:	cmp	r4, #0
    1a1c:	bne	1a4c <sunxi_ion_alloc_alloc_drm+0x68>
    1a20:	ldr	r3, [pc, #592]	@ 1c78 <sunxi_ion_alloc_alloc_drm+0x294>
    1a24:	ldr	r0, [pc, #592]	@ 1c7c <sunxi_ion_alloc_alloc_drm+0x298>
    1a28:	ldr	r3, [r5, r3]
    1a2c:	add	r0, pc, r0
    1a30:	ldr	r1, [r3]
    1a34:	bl	10bc <fputs@plt>
    1a38:	ldr	r0, [sp, #20]
    1a3c:	bl	1080 <pthread_mutex_unlock@plt>
    1a40:	mov	r0, r4
    1a44:	add	sp, sp, #84	@ 0x54
    1a48:	pop	{r4, r5, r6, r7, r8, r9, pc}
    1a4c:	cmp	r7, #0
    1a50:	bgt	1a5c <sunxi_ion_alloc_alloc_drm+0x78>
    1a54:	mov	r4, #0
    1a58:	b	1a38 <sunxi_ion_alloc_alloc_drm+0x54>
    1a5c:	ldr	r0, [r4]
    1a60:	mov	r3, #4096	@ 0x1000
    1a64:	str	r3, [sp, #64]	@ 0x40
    1a68:	mov	r9, #3
    1a6c:	ldr	r1, [pc, #524]	@ 1c80 <sunxi_ion_alloc_alloc_drm+0x29c>
    1a70:	mov	r3, #64	@ 0x40
    1a74:	str	r7, [sp, #60]	@ 0x3c
    1a78:	add	r2, sp, #60	@ 0x3c
    1a7c:	str	r3, [sp, #68]	@ 0x44
    1a80:	str	r9, [sp, #72]	@ 0x48
    1a84:	bl	fa8 <ioctl@plt>
    1a88:	subs	r4, r0, #0
    1a8c:	beq	1ac4 <sunxi_ion_alloc_alloc_drm+0xe0>
    1a90:	ldr	r3, [pc, #480]	@ 1c78 <sunxi_ion_alloc_alloc_drm+0x294>
    1a94:	ldr	r3, [r5, r3]
    1a98:	ldr	r3, [r3]
    1a9c:	str	r3, [sp, #16]
    1aa0:	bl	1098 <__errno_location@plt>
    1aa4:	ldr	r0, [r0]
    1aa8:	bl	fb4 <strerror@plt>
    1aac:	ldr	r1, [pc, #464]	@ 1c84 <sunxi_ion_alloc_alloc_drm+0x2a0>
    1ab0:	mov	r2, r0
    1ab4:	ldr	r0, [sp, #16]
    1ab8:	add	r1, pc, r1
    1abc:	bl	1038 <fprintf@plt>
    1ac0:	b	1a54 <sunxi_ion_alloc_alloc_drm+0x70>
    1ac4:	ldr	r3, [sp, #76]	@ 0x4c
    1ac8:	add	r2, sp, #80	@ 0x50
    1acc:	ldr	r1, [pc, #436]	@ 1c88 <sunxi_ion_alloc_alloc_drm+0x2a4>
    1ad0:	str	r3, [r2, #-48]!	@ 0xffffffd0
    1ad4:	ldr	r3, [r6]
    1ad8:	ldr	r0, [r3]
    1adc:	bl	fa8 <ioctl@plt>
    1ae0:	subs	r8, r0, #0
    1ae4:	beq	1b0c <sunxi_ion_alloc_alloc_drm+0x128>
    1ae8:	ldr	r3, [pc, #392]	@ 1c78 <sunxi_ion_alloc_alloc_drm+0x294>
    1aec:	mov	r2, r8
    1af0:	ldr	r1, [pc, #404]	@ 1c8c <sunxi_ion_alloc_alloc_drm+0x2a8>
    1af4:	ldr	r0, [r5, r3]
    1af8:	add	r1, pc, r1
    1afc:	ldr	r3, [sp, #36]	@ 0x24
    1b00:	ldr	r0, [r0]
    1b04:	bl	1038 <fprintf@plt>
    1b08:	b	1a38 <sunxi_ion_alloc_alloc_drm+0x54>
    1b0c:	vmov.i32	d16, #0	@ 0x00000000
    1b10:	ldr	r3, [sp, #36]	@ 0x24
    1b14:	mov	r2, r9
    1b18:	ldr	r1, [sp, #60]	@ 0x3c
    1b1c:	str	r3, [sp]
    1b20:	mov	r3, #1
    1b24:	vstr	d16, [sp, #8]
    1b28:	bl	1020 <mmap@plt>
    1b2c:	cmn	r0, #1
    1b30:	mov	r4, r0
    1b34:	beq	1a54 <sunxi_ion_alloc_alloc_drm+0x70>
    1b38:	vmov.i32	d16, #0	@ 0x00000000
    1b3c:	ldr	r2, [sp, #76]	@ 0x4c
    1b40:	add	r3, sp, #48	@ 0x30
    1b44:	str	r3, [sp, #44]	@ 0x2c
    1b48:	vstr	d16, [sp, #52]	@ 0x34
    1b4c:	ldr	r3, [r6]
    1b50:	str	r2, [sp, #48]	@ 0x30
    1b54:	mov	r2, #7
    1b58:	str	r2, [sp, #40]	@ 0x28
    1b5c:	add	r2, sp, #40	@ 0x28
    1b60:	ldr	r1, [pc, #296]	@ 1c90 <sunxi_ion_alloc_alloc_drm+0x2ac>
    1b64:	ldr	r0, [r3]
    1b68:	str	r7, [sp, #56]	@ 0x38
    1b6c:	bl	fa8 <ioctl@plt>
    1b70:	subs	r2, r0, #0
    1b74:	beq	1b90 <sunxi_ion_alloc_alloc_drm+0x1ac>
    1b78:	ldr	r3, [pc, #248]	@ 1c78 <sunxi_ion_alloc_alloc_drm+0x294>
    1b7c:	ldr	r1, [pc, #272]	@ 1c94 <sunxi_ion_alloc_alloc_drm+0x2b0>
    1b80:	ldr	r3, [r5, r3]
    1b84:	add	r1, pc, r1
    1b88:	ldr	r0, [r3]
    1b8c:	b	1abc <sunxi_ion_alloc_alloc_drm+0xd8>
    1b90:	ldr	r8, [sp, #52]	@ 0x34
    1b94:	mov	r0, #36	@ 0x24
    1b98:	bl	1014 <malloc@plt>
    1b9c:	cmp	r0, #0
    1ba0:	bne	1c28 <sunxi_ion_alloc_alloc_drm+0x244>
    1ba4:	ldr	r3, [pc, #204]	@ 1c78 <sunxi_ion_alloc_alloc_drm+0x294>
    1ba8:	ldr	r0, [pc, #232]	@ 1c98 <sunxi_ion_alloc_alloc_drm+0x2b4>
    1bac:	ldr	r3, [r5, r3]
    1bb0:	add	r0, pc, r0
    1bb4:	ldr	r3, [r3]
    1bb8:	str	r3, [sp, #16]
    1bbc:	mov	r1, r3
    1bc0:	bl	10bc <fputs@plt>
    1bc4:	ldr	r1, [sp, #60]	@ 0x3c
    1bc8:	mov	r0, r4
    1bcc:	bl	fc0 <munmap@plt>
    1bd0:	subs	r2, r0, #0
    1bd4:	beq	1be8 <sunxi_ion_alloc_alloc_drm+0x204>
    1bd8:	ldr	r1, [pc, #188]	@ 1c9c <sunxi_ion_alloc_alloc_drm+0x2b8>
    1bdc:	ldr	r0, [sp, #16]
    1be0:	add	r1, pc, r1
    1be4:	bl	1038 <fprintf@plt>
    1be8:	ldr	r0, [sp, #36]	@ 0x24
    1bec:	bl	10d4 <close@plt>
    1bf0:	ldr	r3, [sp, #76]	@ 0x4c
    1bf4:	add	r2, sp, #80	@ 0x50
    1bf8:	ldr	r1, [pc, #160]	@ 1ca0 <sunxi_ion_alloc_alloc_drm+0x2bc>
    1bfc:	str	r3, [r2, #-52]!	@ 0xffffffcc
    1c00:	ldr	r3, [r6]
    1c04:	ldr	r0, [r3]
    1c08:	bl	fa8 <ioctl@plt>
    1c0c:	subs	r2, r0, #0
    1c10:	beq	1a38 <sunxi_ion_alloc_alloc_drm+0x54>
    1c14:	ldr	r1, [pc, #136]	@ 1ca4 <sunxi_ion_alloc_alloc_drm+0x2c0>
    1c18:	ldr	r0, [sp, #16]
    1c1c:	add	r1, pc, r1
    1c20:	bl	1038 <fprintf@plt>
    1c24:	b	1a38 <sunxi_ion_alloc_alloc_drm+0x54>
    1c28:	ldr	r3, [sp, #32]
    1c2c:	str	r7, [r0, #16]
    1c30:	str	r3, [r0, #28]
    1c34:	ldr	r3, [sp, #36]	@ 0x24
    1c38:	str	r8, [r0, #8]
    1c3c:	str	r3, [r0, #32]
    1c40:	ldr	r3, [r6]
    1c44:	str	r4, [r0, #24]
    1c48:	ldr	r2, [r3, #12]
    1c4c:	add	r3, r3, #8
    1c50:	str	r4, [r0, #12]
    1c54:	str	r4, [r0, #20]
    1c58:	str	r0, [r3, #4]
    1c5c:	str	r3, [r0]
    1c60:	str	r2, [r0, #4]
    1c64:	str	r0, [r2]
    1c68:	b	1a38 <sunxi_ion_alloc_alloc_drm+0x54>
    1c6c:	andeq	r2, r1, ip, lsl r5
    1c70:	andeq	r0, r0, r8, lsr #1
    1c74:	andeq	r0, r0, r8, asr #1
    1c78:	andeq	r0, r0, ip, asr #1
    1c7c:	andeq	r1, r0, r2, asr #17
    1c80:	andsgt	r4, r4, r0, lsl #18
    1c84:	andeq	r1, r0, r3, asr r8
    1c88:	andgt	r4, r8, r2, lsl #18
    1c8c:	muleq	r0, r3, r6
    1c90:	andgt	r4, r8, r6, lsl #18
    1c94:	muleq	r0, pc, r7	@ <UNPREDICTABLE>
    1c98:	andeq	r1, r0, r0, asr r6
    1c9c:	andeq	r1, r0, fp, lsr r6
    1ca0:	andgt	r4, r4, r1, lsl #18
    1ca4:	andeq	r1, r0, r4, lsl r6

00001ca8 <sunxi_ion_alloc_get_total_size>:
    1ca8:	ldr	r0, [pc, #184]	@ 1d68 <sunxi_ion_alloc_get_total_size+0xc0>
    1cac:	mov	r1, #1
    1cb0:	push	{r4, r5, r6, r7, lr}
    1cb4:	sub	sp, sp, #20
    1cb8:	add	r0, pc, r0
    1cbc:	ldr	r4, [pc, #168]	@ 1d6c <sunxi_ion_alloc_get_total_size+0xc4>
    1cc0:	bl	10b0 <open@plt>
    1cc4:	subs	r6, r0, #0
    1cc8:	add	r4, pc, r4
    1ccc:	bge	1cf8 <sunxi_ion_alloc_get_total_size+0x50>
    1cd0:	ldr	r3, [pc, #152]	@ 1d70 <sunxi_ion_alloc_get_total_size+0xc8>
    1cd4:	mov	r5, #0
    1cd8:	ldr	r0, [pc, #148]	@ 1d74 <sunxi_ion_alloc_get_total_size+0xcc>
    1cdc:	ldr	r3, [r4, r3]
    1ce0:	add	r0, pc, r0
    1ce4:	ldr	r1, [r3]
    1ce8:	bl	10bc <fputs@plt>
    1cec:	mov	r0, r5
    1cf0:	add	sp, sp, #20
    1cf4:	pop	{r4, r5, r6, r7, pc}
    1cf8:	ldr	r1, [pc, #120]	@ 1d78 <sunxi_ion_alloc_get_total_size+0xd0>
    1cfc:	mov	r3, #10
    1d00:	str	r3, [sp, #8]
    1d04:	add	r2, sp, #8
    1d08:	ldr	r3, [pc, #108]	@ 1d7c <sunxi_ion_alloc_get_total_size+0xd4>
    1d0c:	ldr	r7, [r4, r3]
    1d10:	str	r7, [sp, #12]
    1d14:	bl	fa8 <ioctl@plt>
    1d18:	subs	r5, r0, #0
    1d1c:	ldrge	r5, [r7]
    1d20:	bge	1d54 <sunxi_ion_alloc_get_total_size+0xac>
    1d24:	ldr	r3, [pc, #68]	@ 1d70 <sunxi_ion_alloc_get_total_size+0xc8>
    1d28:	ldr	r3, [r4, r3]
    1d2c:	ldr	r3, [r3]
    1d30:	str	r3, [sp, #4]
    1d34:	bl	1098 <__errno_location@plt>
    1d38:	ldr	r0, [r0]
    1d3c:	bl	fb4 <strerror@plt>
    1d40:	ldr	r1, [pc, #56]	@ 1d80 <sunxi_ion_alloc_get_total_size+0xd8>
    1d44:	mov	r2, r0
    1d48:	ldr	r0, [sp, #4]
    1d4c:	add	r1, pc, r1
    1d50:	bl	1038 <fprintf@plt>
    1d54:	cmp	r6, #0
    1d58:	beq	1cec <sunxi_ion_alloc_get_total_size+0x44>
    1d5c:	mov	r0, r6
    1d60:	bl	10d4 <close@plt>
    1d64:	b	1cec <sunxi_ion_alloc_get_total_size+0x44>
    1d68:	andeq	r1, r0, lr, ror #8
    1d6c:	andeq	r2, r1, ip, asr #4
    1d70:	andeq	r0, r0, ip, asr #1
    1d74:	andeq	r1, r0, r0, ror #12
    1d78:	andgt	r4, r8, r6, lsl #18
    1d7c:	ldrdeq	r0, [r0], -r4
    1d80:	andeq	r1, r0, lr, lsl r6

00001d84 <sunxi_ion_alloc_write>:
    1d84:	push	{r4, lr}
    1d88:	bl	ff0 <memcpy@plt>
    1d8c:	mvn	r0, #0
    1d90:	pop	{r4, pc}

00001d94 <sunxi_ion_alloc_phy2vir_cpu>:
    1d94:	push	{r0, r1, r2, r4, r5, lr}
    1d98:	subs	r4, r0, #0
    1d9c:	ldr	r5, [pc, #192]	@ 1e64 <sunxi_ion_alloc_phy2vir_cpu+0xd0>
    1da0:	add	r5, pc, r5
    1da4:	bne	1dcc <sunxi_ion_alloc_phy2vir_cpu+0x38>
    1da8:	ldr	r3, [pc, #184]	@ 1e68 <sunxi_ion_alloc_phy2vir_cpu+0xd4>
    1dac:	ldr	r0, [pc, #184]	@ 1e6c <sunxi_ion_alloc_phy2vir_cpu+0xd8>
    1db0:	ldr	r3, [r5, r3]
    1db4:	add	r0, pc, r0
    1db8:	ldr	r1, [r3]
    1dbc:	bl	10bc <fputs@plt>
    1dc0:	mov	r0, r4
    1dc4:	add	sp, sp, #12
    1dc8:	pop	{r4, r5, pc}
    1dcc:	ldr	r3, [pc, #156]	@ 1e70 <sunxi_ion_alloc_phy2vir_cpu+0xdc>
    1dd0:	ldr	r3, [r5, r3]
    1dd4:	str	r3, [sp, #4]
    1dd8:	mov	r0, r3
    1ddc:	bl	108c <pthread_mutex_lock@plt>
    1de0:	ldr	r3, [pc, #140]	@ 1e74 <sunxi_ion_alloc_phy2vir_cpu+0xe0>
    1de4:	ldr	r3, [r5, r3]
    1de8:	ldr	r2, [r3]
    1dec:	ldr	r3, [r2, #8]!
    1df0:	cmp	r3, r2
    1df4:	ldr	ip, [r3]
    1df8:	bne	1e28 <sunxi_ion_alloc_phy2vir_cpu+0x94>
    1dfc:	ldr	r3, [pc, #100]	@ 1e68 <sunxi_ion_alloc_phy2vir_cpu+0xd4>
    1e00:	ldr	r2, [pc, #112]	@ 1e78 <sunxi_ion_alloc_phy2vir_cpu+0xe4>
    1e04:	ldr	r0, [r5, r3]
    1e08:	mov	r3, r4
    1e0c:	ldr	r1, [pc, #104]	@ 1e7c <sunxi_ion_alloc_phy2vir_cpu+0xe8>
    1e10:	mov	r4, #0
    1e14:	add	r2, pc, r2
    1e18:	add	r1, pc, r1
    1e1c:	ldr	r0, [r0]
    1e20:	bl	1038 <fprintf@plt>
    1e24:	b	1e50 <sunxi_ion_alloc_phy2vir_cpu+0xbc>
    1e28:	ldr	r1, [r3, #8]
    1e2c:	cmp	r4, r1
    1e30:	bcc	1e5c <sunxi_ion_alloc_phy2vir_cpu+0xc8>
    1e34:	ldr	r0, [r3, #16]
    1e38:	add	r0, r1, r0
    1e3c:	cmp	r4, r0
    1e40:	bcs	1e5c <sunxi_ion_alloc_phy2vir_cpu+0xc8>
    1e44:	ldr	r3, [r3, #12]
    1e48:	sub	r3, r3, r1
    1e4c:	add	r4, r4, r3
    1e50:	ldr	r0, [sp, #4]
    1e54:	bl	1080 <pthread_mutex_unlock@plt>
    1e58:	b	1dc0 <sunxi_ion_alloc_phy2vir_cpu+0x2c>
    1e5c:	mov	r3, ip
    1e60:	b	1df0 <sunxi_ion_alloc_phy2vir_cpu+0x5c>
    1e64:	andeq	r2, r1, r4, ror r1
    1e68:	andeq	r0, r0, ip, asr #1
    1e6c:	ldrdeq	r1, [r0], -sp
    1e70:	andeq	r0, r0, r8, lsr #1
    1e74:	andeq	r0, r0, r8, asr #1
    1e78:	muleq	r0, r4, r2
    1e7c:	muleq	r0, r7, r5

00001e80 <sunxi_ion_alloc_get_bufferFd>:
    1e80:	push	{r0, r1, r2, r4, r5, lr}
    1e84:	subs	r4, r0, #0
    1e88:	ldr	r5, [pc, #176]	@ 1f40 <sunxi_ion_alloc_get_bufferFd+0xc0>
    1e8c:	add	r5, pc, r5
    1e90:	bne	1eb8 <sunxi_ion_alloc_get_bufferFd+0x38>
    1e94:	ldr	r3, [pc, #168]	@ 1f44 <sunxi_ion_alloc_get_bufferFd+0xc4>
    1e98:	ldr	r0, [pc, #168]	@ 1f48 <sunxi_ion_alloc_get_bufferFd+0xc8>
    1e9c:	ldr	r3, [r5, r3]
    1ea0:	add	r0, pc, r0
    1ea4:	ldr	r1, [r3]
    1ea8:	bl	10bc <fputs@plt>
    1eac:	mov	r0, r4
    1eb0:	add	sp, sp, #12
    1eb4:	pop	{r4, r5, pc}
    1eb8:	ldr	r3, [pc, #140]	@ 1f4c <sunxi_ion_alloc_get_bufferFd+0xcc>
    1ebc:	ldr	r3, [r5, r3]
    1ec0:	str	r3, [sp, #4]
    1ec4:	mov	r0, r3
    1ec8:	bl	108c <pthread_mutex_lock@plt>
    1ecc:	ldr	r3, [pc, #124]	@ 1f50 <sunxi_ion_alloc_get_bufferFd+0xd0>
    1ed0:	ldr	r3, [r5, r3]
    1ed4:	ldr	r1, [r3]
    1ed8:	ldr	r3, [r1, #8]!
    1edc:	cmp	r3, r1
    1ee0:	ldr	r0, [r3]
    1ee4:	bne	1f0c <sunxi_ion_alloc_get_bufferFd+0x8c>
    1ee8:	ldr	r3, [pc, #84]	@ 1f44 <sunxi_ion_alloc_get_bufferFd+0xc4>
    1eec:	mov	r2, r4
    1ef0:	ldr	r1, [pc, #92]	@ 1f54 <sunxi_ion_alloc_get_bufferFd+0xd4>
    1ef4:	mov	r4, #0
    1ef8:	ldr	r3, [r5, r3]
    1efc:	add	r1, pc, r1
    1f00:	ldr	r0, [r3]
    1f04:	bl	1038 <fprintf@plt>
    1f08:	b	1f2c <sunxi_ion_alloc_get_bufferFd+0xac>
    1f0c:	ldr	r2, [r3, #12]
    1f10:	cmp	r4, r2
    1f14:	bcc	1f38 <sunxi_ion_alloc_get_bufferFd+0xb8>
    1f18:	ldr	ip, [r3, #16]
    1f1c:	add	r2, r2, ip
    1f20:	cmp	r4, r2
    1f24:	bcs	1f38 <sunxi_ion_alloc_get_bufferFd+0xb8>
    1f28:	ldr	r4, [r3, #32]
    1f2c:	ldr	r0, [sp, #4]
    1f30:	bl	1080 <pthread_mutex_unlock@plt>
    1f34:	b	1eac <sunxi_ion_alloc_get_bufferFd+0x2c>
    1f38:	mov	r3, r0
    1f3c:	b	1edc <sunxi_ion_alloc_get_bufferFd+0x5c>
    1f40:	andeq	r2, r1, r8, lsl #1
    1f44:	andeq	r0, r0, ip, asr #1
    1f48:	andeq	r1, r0, r6, lsr r5
    1f4c:	andeq	r0, r0, r8, lsr #1
    1f50:	andeq	r0, r0, r8, asr #1
    1f54:	andeq	r1, r0, r8, asr #3

00001f58 <sunxi_ion_alloc_flush_cache>:
    1f58:	push	{r0, r1, r4, lr}
    1f5c:	mov	r2, sp
    1f60:	ldr	r4, [pc, #76]	@ 1fb4 <sunxi_ion_alloc_flush_cache+0x5c>
    1f64:	ldr	r3, [pc, #76]	@ 1fb8 <sunxi_ion_alloc_flush_cache+0x60>
    1f68:	add	r4, pc, r4
    1f6c:	add	r1, r0, r1
    1f70:	str	r0, [sp]
    1f74:	str	r1, [sp, #4]
    1f78:	mov	r1, #5
    1f7c:	ldr	r3, [r4, r3]
    1f80:	ldr	r3, [r3]
    1f84:	ldr	r0, [r3]
    1f88:	bl	fa8 <ioctl@plt>
    1f8c:	cmp	r0, #0
    1f90:	beq	1fac <sunxi_ion_alloc_flush_cache+0x54>
    1f94:	ldr	r3, [pc, #32]	@ 1fbc <sunxi_ion_alloc_flush_cache+0x64>
    1f98:	ldr	r0, [pc, #32]	@ 1fc0 <sunxi_ion_alloc_flush_cache+0x68>
    1f9c:	ldr	r3, [r4, r3]
    1fa0:	add	r0, pc, r0
    1fa4:	ldr	r1, [r3]
    1fa8:	bl	10bc <fputs@plt>
    1fac:	add	sp, sp, #8
    1fb0:	pop	{r4, pc}
    1fb4:	andeq	r1, r1, ip, lsr #31
    1fb8:	andeq	r0, r0, r8, asr #1
    1fbc:	andeq	r0, r0, ip, asr #1
    1fc0:	andeq	r1, r0, r4, asr r4

00001fc4 <sunxi_ion_alloc_setup>:
    1fc4:	mvn	r0, #0
    1fc8:	bx	lr

00001fcc <sunxi_ion_alloc_copy>:
    1fcc:	push	{r4, lr}
    1fd0:	bl	ff0 <memcpy@plt>
    1fd4:	mvn	r0, #0
    1fd8:	pop	{r4, pc}

00001fdc <sunxi_ion_alloc_read>:
    1fdc:	push	{r4, lr}
    1fe0:	bl	ff0 <memcpy@plt>
    1fe4:	mvn	r0, #0
    1fe8:	pop	{r4, pc}

00001fec <sunxi_ion_alloc_close>:
    1fec:	push	{r0, r1, r2, r4, r5, lr}
    1ff0:	ldr	r4, [pc, #160]	@ 2098 <sunxi_ion_alloc_close+0xac>
    1ff4:	ldr	r3, [pc, #160]	@ 209c <sunxi_ion_alloc_close+0xb0>
    1ff8:	add	r4, pc, r4
    1ffc:	ldr	r3, [r4, r3]
    2000:	str	r3, [sp, #4]
    2004:	mov	r0, r3
    2008:	bl	108c <pthread_mutex_lock@plt>
    200c:	ldr	r3, [pc, #140]	@ 20a0 <sunxi_ion_alloc_close+0xb4>
    2010:	ldr	r4, [r4, r3]
    2014:	ldr	r2, [r4]
    2018:	ldr	r3, [r2, #16]
    201c:	sub	r3, r3, #1
    2020:	str	r3, [r2, #16]
    2024:	cmp	r3, #0
    2028:	ldrle	r0, [r2, #8]
    202c:	ldrle	r5, [r0]
    2030:	ble	205c <sunxi_ion_alloc_close+0x70>
    2034:	ldr	r0, [sp, #4]
    2038:	add	sp, sp, #12
    203c:	pop	{r4, r5, lr}
    2040:	b	1080 <pthread_mutex_unlock@plt>
    2044:	ldm	r0, {r2, r3}
    2048:	str	r3, [r2, #4]
    204c:	str	r2, [r3]
    2050:	bl	10e0 <free@plt>
    2054:	mov	r0, r5
    2058:	ldr	r5, [r5]
    205c:	ldr	r3, [r4]
    2060:	add	r2, r3, #8
    2064:	cmp	r0, r2
    2068:	bne	2044 <sunxi_ion_alloc_close+0x58>
    206c:	ldr	r0, [r3]
    2070:	mov	r5, #0
    2074:	bl	10d4 <close@plt>
    2078:	ldr	r3, [r4]
    207c:	str	r5, [r3]
    2080:	ldr	r0, [r3, #4]
    2084:	bl	10d4 <close@plt>
    2088:	ldr	r0, [r4]
    208c:	bl	10e0 <free@plt>
    2090:	str	r5, [r4]
    2094:	b	2034 <sunxi_ion_alloc_close+0x48>
    2098:	andeq	r1, r1, ip, lsl pc
    209c:	andeq	r0, r0, r8, lsr #1
    20a0:	andeq	r0, r0, r8, asr #1

000020a4 <sunxi_ion_flush_cache_all>:
    20a4:	ldr	r3, [pc, #28]	@ 20c8 <sunxi_ion_flush_cache_all+0x24>
    20a8:	mov	r1, #6
    20ac:	ldr	r2, [pc, #24]	@ 20cc <sunxi_ion_flush_cache_all+0x28>
    20b0:	add	r3, pc, r3
    20b4:	ldr	r3, [r3, r2]
    20b8:	mov	r2, #0
    20bc:	ldr	r3, [r3]
    20c0:	ldr	r0, [r3]
    20c4:	b	fa8 <ioctl@plt>
    20c8:	andeq	r1, r1, r4, ror #28
    20cc:	andeq	r0, r0, r8, asr #1

000020d0 <GetMemAdapterOpsS>:
    20d0:	ldr	r3, [pc, #28]	@ 20f4 <GetMemAdapterOpsS+0x24>
    20d4:	sub	sp, sp, #8
    20d8:	ldr	r2, [pc, #24]	@ 20f8 <GetMemAdapterOpsS+0x28>
    20dc:	add	r3, pc, r3
    20e0:	ldr	r3, [r3, r2]
    20e4:	str	r3, [sp, #4]
    20e8:	mov	r0, r3
    20ec:	add	sp, sp, #8
    20f0:	bx	lr
    20f4:	andeq	r1, r1, r8, lsr lr
    20f8:	andeq	r0, r0, ip, lsr #1

000020fc <nv_rotage90>:
    20fc:	push	{r4, r5, r6, r7, r8, r9, lr}
    2100:	sub	ip, r1, #2
    2104:	mul	lr, r1, r0
    2108:	rsb	r8, r1, #0
    210c:	sub	r7, r1, #1
    2110:	add	ip, ip, lr
    2114:	mov	r5, #0
    2118:	add	r4, r2, lr
    211c:	add	ip, r3, ip
    2120:	cmp	r5, r1
    2124:	bne	216c <nv_rotage90+0x70>
    2128:	lsr	r0, r0, #1
    212c:	bic	lr, r5, #1
    2130:	sub	lr, ip, lr
    2134:	lsl	r6, r0, #1
    2138:	cmp	ip, lr
    213c:	popeq	{r4, r5, r6, r7, r8, r9, pc}
    2140:	mov	r2, r4
    2144:	mov	r3, ip
    2148:	mov	r1, #0
    214c:	b	2194 <nv_rotage90+0x98>
    2150:	ldrb	r9, [r2], #1
    2154:	strb	r9, [lr, r8]
    2158:	cmp	r2, r6
    215c:	add	lr, lr, r1
    2160:	bne	2150 <nv_rotage90+0x54>
    2164:	add	r5, r5, #1
    2168:	b	2120 <nv_rotage90+0x24>
    216c:	sub	lr, r7, r5
    2170:	add	lr, r3, lr
    2174:	add	r6, r2, r0
    2178:	b	2158 <nv_rotage90+0x5c>
    217c:	ldrb	r7, [r2, #-2]
    2180:	add	r1, r1, #1
    2184:	strb	r7, [r3]
    2188:	ldrb	r7, [r2, #-1]
    218c:	strb	r7, [r3, #1]
    2190:	add	r3, r3, r5
    2194:	cmp	r1, r0
    2198:	add	r2, r2, #2
    219c:	bne	217c <nv_rotage90+0x80>
    21a0:	add	r4, r4, r6
    21a4:	sub	ip, ip, #2
    21a8:	b	2138 <nv_rotage90+0x3c>

000021ac <nv_rotage270>:
    21ac:	mul	ip, r1, r0
    21b0:	push	{r4, r5, r6, r7, r8, lr}
    21b4:	mov	r4, #0
    21b8:	sub	r6, ip, r1
    21bc:	add	r5, r2, ip
    21c0:	add	ip, ip, r6, lsr #1
    21c4:	add	ip, r3, ip
    21c8:	cmp	r4, r1
    21cc:	bne	2214 <nv_rotage270+0x68>
    21d0:	lsr	r0, r0, #1
    21d4:	bic	lr, r4, #1
    21d8:	add	lr, ip, lr
    21dc:	lsl	r6, r0, #1
    21e0:	cmp	ip, lr
    21e4:	popeq	{r4, r5, r6, r7, r8, pc}
    21e8:	mov	r2, r5
    21ec:	mov	r3, ip
    21f0:	mov	r1, #0
    21f4:	b	223c <nv_rotage270+0x90>
    21f8:	ldrb	r8, [r2], #1
    21fc:	strb	r8, [lr, r1]
    2200:	cmp	r2, r7
    2204:	sub	lr, lr, r1
    2208:	bne	21f8 <nv_rotage270+0x4c>
    220c:	add	r4, r4, #1
    2210:	b	21c8 <nv_rotage270+0x1c>
    2214:	add	lr, r4, r6
    2218:	add	lr, r3, lr
    221c:	add	r7, r2, r0
    2220:	b	2200 <nv_rotage270+0x54>
    2224:	ldrb	r7, [r2, #-2]
    2228:	add	r1, r1, #1
    222c:	strb	r7, [r3]
    2230:	ldrb	r7, [r2, #-1]
    2234:	strb	r7, [r3, #1]
    2238:	sub	r3, r3, r4
    223c:	cmp	r1, r0
    2240:	add	r2, r2, #2
    2244:	bne	2224 <nv_rotage270+0x78>
    2248:	add	r5, r5, r6
    224c:	add	ip, ip, #2
    2250:	b	21e0 <nv_rotage270+0x34>

00002254 <DispSetRotateAngel>:
    2254:	str	r1, [r0, #92]	@ 0x5c
    2258:	mov	r0, #0
    225c:	bx	lr

00002260 <DispSetRoute>:
    2260:	str	r1, [r0, #96]	@ 0x60
    2264:	mov	r0, #0
    2268:	bx	lr

0000226c <DispGetScreenWidth>:
    226c:	vmov.i32	q8, #0	@ 0x00000000
    2270:	push	{r0, r1, r2, r3, r4, lr}
    2274:	mov	r1, #7
    2278:	ldr	r0, [r0, #64]	@ 0x40
    227c:	mov	r2, sp
    2280:	vst1.8	{d16-d17}, [sp :64]
    2284:	bl	fa8 <ioctl@plt>
    2288:	add	sp, sp, #20
    228c:	pop	{pc}		@ (ldr pc, [sp], #4)

00002290 <DispGetScreenHeight>:
    2290:	vmov.i32	q8, #0	@ 0x00000000
    2294:	push	{r0, r1, r2, r3, r4, lr}
    2298:	mov	r1, #8
    229c:	ldr	r0, [r0, #64]	@ 0x40
    22a0:	mov	r2, sp
    22a4:	vst1.8	{d16-d17}, [sp :64]
    22a8:	bl	fa8 <ioctl@plt>
    22ac:	add	sp, sp, #20
    22b0:	pop	{pc}		@ (ldr pc, [sp], #4)
    22b4:	vmov.i32	q8, #0	@ 0x00000000
    22b8:	push	{r0, r1, r2, r3, r4, lr}
    22bc:	vst1.8	{d16-d17}, [sp :64]
    22c0:	str	r2, [sp, #4]
    22c4:	mov	r2, #1
    22c8:	str	r2, [sp, #8]
    22cc:	mov	r2, sp
    22d0:	bl	fa8 <ioctl@plt>
    22d4:	adds	r0, r0, #0
    22d8:	movne	r0, #1
    22dc:	rsb	r0, r0, #0
    22e0:	add	sp, sp, #20
    22e4:	pop	{pc}		@ (ldr pc, [sp], #4)
    22e8:	mov	r2, r1
    22ec:	mov	r1, #72	@ 0x48
    22f0:	b	22b4 <DispGetScreenHeight+0x24>
    22f4:	mov	r2, r1
    22f8:	mov	r1, #71	@ 0x47
    22fc:	b	22b4 <DispGetScreenHeight+0x24>
    2300:	push	{r4, r5, r6, r7, lr}
    2304:	mov	r6, r1
    2308:	sub	sp, sp, #188	@ 0xbc
    230c:	mov	r7, r2
    2310:	mov	r5, r0
    2314:	mov	r2, #184	@ 0xb8
    2318:	mov	r1, #0
    231c:	mov	r0, sp
    2320:	mov	r4, sp
    2324:	bl	1068 <memset@plt>
    2328:	lsr	r3, r6, #2
    232c:	mov	r1, sp
    2330:	str	r3, [sp, #172]	@ 0xac
    2334:	and	r6, r6, #3
    2338:	str	r6, [sp, #176]	@ 0xb0
    233c:	mov	r0, r5
    2340:	bl	22e8 <DispGetScreenHeight+0x58>
    2344:	ldr	ip, [r7, #8]
    2348:	add	r0, r7, #12
    234c:	mov	r1, #0
    2350:	ldm	r0, {r0, r2, r3}
    2354:	str	r1, [sp, #120]	@ 0x78
    2358:	str	r0, [sp, #132]	@ 0x84
    235c:	ldr	r0, [r7, #28]
    2360:	str	r2, [sp, #140]	@ 0x8c
    2364:	str	r0, [sp, #96]	@ 0x60
    2368:	ldr	r0, [r7, #24]
    236c:	str	r3, [sp, #148]	@ 0x94
    2370:	ldr	r2, [r7]
    2374:	sub	r0, r0, #1
    2378:	ldr	r3, [r7, #4]
    237c:	str	ip, [sp, #124]	@ 0x7c
    2380:	str	r1, [sp, #128]	@ 0x80
    2384:	str	r1, [sp, #136]	@ 0x88
    2388:	str	r1, [sp, #144]	@ 0x90
    238c:	str	r2, [sp, #56]	@ 0x38
    2390:	str	r3, [sp, #60]	@ 0x3c
    2394:	cmp	r0, #13
    2398:	addls	pc, pc, r0, lsl #2
    239c:	b	243c <DispGetScreenHeight+0x1ac>
    23a0:	b	23d8 <DispGetScreenHeight+0x148>
    23a4:	b	243c <DispGetScreenHeight+0x1ac>
    23a8:	b	243c <DispGetScreenHeight+0x1ac>
    23ac:	b	23d8 <DispGetScreenHeight+0x148>
    23b0:	b	242c <DispGetScreenHeight+0x19c>
    23b4:	b	23f8 <DispGetScreenHeight+0x168>
    23b8:	b	243c <DispGetScreenHeight+0x1ac>
    23bc:	b	243c <DispGetScreenHeight+0x1ac>
    23c0:	b	243c <DispGetScreenHeight+0x1ac>
    23c4:	b	243c <DispGetScreenHeight+0x1ac>
    23c8:	b	243c <DispGetScreenHeight+0x1ac>
    23cc:	b	243c <DispGetScreenHeight+0x1ac>
    23d0:	b	243c <DispGetScreenHeight+0x1ac>
    23d4:	b	2434 <DispGetScreenHeight+0x1a4>
    23d8:	lsr	r3, r3, #1
    23dc:	mov	r1, #72	@ 0x48
    23e0:	lsr	r2, r2, #1
    23e4:	str	r1, [sp, #92]	@ 0x5c
    23e8:	str	r2, [sp, #64]	@ 0x40
    23ec:	str	r3, [sp, #68]	@ 0x44
    23f0:	str	r2, [sp, #72]	@ 0x48
    23f4:	b	2414 <DispGetScreenHeight+0x184>
    23f8:	mov	r1, #76	@ 0x4c
    23fc:	lsr	r2, r2, #1
    2400:	lsr	r3, r3, #1
    2404:	str	r1, [sp, #92]	@ 0x5c
    2408:	str	r2, [sp, #64]	@ 0x40
    240c:	str	r2, [sp, #72]	@ 0x48
    2410:	str	r3, [sp, #68]	@ 0x44
    2414:	str	r3, [sp, #76]	@ 0x4c
    2418:	mov	r1, r4
    241c:	mov	r0, r5
    2420:	bl	22f4 <DispGetScreenHeight+0x64>
    2424:	add	sp, sp, #188	@ 0xbc
    2428:	pop	{r4, r5, r6, r7, pc}
    242c:	mov	r1, #77	@ 0x4d
    2430:	b	23fc <DispGetScreenHeight+0x16c>
    2434:	mov	r1, #67	@ 0x43
    2438:	b	23fc <DispGetScreenHeight+0x16c>
    243c:	str	r1, [sp, #92]	@ 0x5c
    2440:	str	r2, [sp, #64]	@ 0x40
    2444:	b	23ec <DispGetScreenHeight+0x15c>
    2448:	push	{r4, r5, r6, r7, lr}
    244c:	mov	r5, r1
    2450:	sub	sp, sp, #188	@ 0xbc
    2454:	mov	r6, r2
    2458:	mov	r7, r0
    245c:	mov	r2, #184	@ 0xb8
    2460:	mov	r1, #0
    2464:	mov	r0, sp
    2468:	bl	1068 <memset@plt>
    246c:	lsr	r3, r5, #2
    2470:	mov	r1, sp
    2474:	str	r3, [sp, #172]	@ 0xac
    2478:	and	r5, r5, #3
    247c:	str	r5, [sp, #176]	@ 0xb0
    2480:	mov	r0, r7
    2484:	bl	22e8 <DispGetScreenHeight+0x58>
    2488:	ldr	r2, [r6, #12]
    248c:	mov	r3, #0
    2490:	str	r3, [sp, #36]	@ 0x24
    2494:	mov	r1, sp
    2498:	str	r2, [sp, #32]
    249c:	mov	r0, r7
    24a0:	ldr	r2, [r6, #16]
    24a4:	str	r3, [sp, #44]	@ 0x2c
    24a8:	str	r2, [sp, #40]	@ 0x28
    24ac:	ldr	r2, [r6, #20]
    24b0:	str	r3, [sp, #52]	@ 0x34
    24b4:	str	r2, [sp, #48]	@ 0x30
    24b8:	bl	22f4 <DispGetScreenHeight+0x64>
    24bc:	add	sp, sp, #188	@ 0xbc
    24c0:	pop	{r4, r5, r6, r7, pc}

000024c4 <DispSetEnable>:
    24c4:	push	{r4, r5, r6, lr}
    24c8:	mov	r4, r0
    24cc:	sub	sp, sp, #184	@ 0xb8
    24d0:	mov	r6, r1
    24d4:	mov	r2, #184	@ 0xb8
    24d8:	mov	r1, #0
    24dc:	mov	r0, sp
    24e0:	mov	r5, sp
    24e4:	bl	1068 <memset@plt>
    24e8:	ldr	r3, [r4, #88]	@ 0x58
    24ec:	mov	r1, sp
    24f0:	ldr	r0, [r4, #64]	@ 0x40
    24f4:	lsr	r2, r3, #2
    24f8:	and	r3, r3, #3
    24fc:	str	r3, [sp, #176]	@ 0xb0
    2500:	str	r2, [sp, #172]	@ 0xac
    2504:	bl	22e8 <DispGetScreenHeight+0x58>
    2508:	ldr	r3, [r4, #104]	@ 0x68
    250c:	strb	r6, [sp, #168]	@ 0xa8
    2510:	str	r3, [sp, #8]
    2514:	ldr	r3, [r4, #108]	@ 0x6c
    2518:	str	r3, [sp, #12]
    251c:	ldr	r3, [r4, #112]	@ 0x70
    2520:	str	r3, [sp, #16]
    2524:	ldr	r3, [r4, #116]	@ 0x74
    2528:	str	r3, [sp, #20]
    252c:	ldr	r3, [r4, #100]	@ 0x64
    2530:	cmp	r3, #1
    2534:	beq	2564 <DispSetEnable+0xa0>
    2538:	bcc	2558 <DispSetEnable+0x94>
    253c:	cmp	r3, #2
    2540:	beq	256c <DispSetEnable+0xa8>
    2544:	ldr	r0, [r4, #64]	@ 0x40
    2548:	mov	r1, r5
    254c:	bl	22f4 <DispGetScreenHeight+0x64>
    2550:	add	sp, sp, #184	@ 0xb8
    2554:	pop	{r4, r5, r6, pc}
    2558:	mov	r3, #11
    255c:	strb	r3, [sp, #4]
    2560:	b	2544 <DispSetEnable+0x80>
    2564:	mov	r3, #5
    2568:	b	255c <DispSetEnable+0x98>
    256c:	mov	r3, #0
    2570:	b	255c <DispSetEnable+0x98>

00002574 <DispSetSrcRect>:
    2574:	push	{r4, r5, r6, lr}
    2578:	mov	r6, r0
    257c:	sub	sp, sp, #184	@ 0xb8
    2580:	mov	r5, r1
    2584:	mov	r2, #184	@ 0xb8
    2588:	mov	r1, #0
    258c:	mov	r0, sp
    2590:	bl	1068 <memset@plt>
    2594:	ldr	r3, [r6, #88]	@ 0x58
    2598:	mov	r1, sp
    259c:	ldr	r0, [r6, #64]	@ 0x40
    25a0:	lsr	r2, r3, #2
    25a4:	and	r3, r3, #3
    25a8:	str	r2, [sp, #172]	@ 0xac
    25ac:	str	r3, [sp, #176]	@ 0xb0
    25b0:	bl	22e8 <DispGetScreenHeight+0x58>
    25b4:	ldmib	r5, {r0, r1, r2}
    25b8:	mov	r3, #0
    25bc:	ldr	ip, [r5]
    25c0:	str	r0, [sp, #132]	@ 0x84
    25c4:	str	r1, [sp, #140]	@ 0x8c
    25c8:	mov	r1, sp
    25cc:	ldr	r0, [r6, #64]	@ 0x40
    25d0:	str	r3, [sp, #120]	@ 0x78
    25d4:	str	ip, [sp, #124]	@ 0x7c
    25d8:	str	r3, [sp, #128]	@ 0x80
    25dc:	str	r3, [sp, #136]	@ 0x88
    25e0:	str	r3, [sp, #144]	@ 0x90
    25e4:	str	r2, [sp, #148]	@ 0x94
    25e8:	bl	22f4 <DispGetScreenHeight+0x64>
    25ec:	add	sp, sp, #184	@ 0xb8
    25f0:	pop	{r4, r5, r6, pc}

000025f4 <DispSetRect>:
    25f4:	push	{r4, r5, r6, lr}
    25f8:	mov	r5, r0
    25fc:	sub	sp, sp, #184	@ 0xb8
    2600:	mov	r4, r1
    2604:	mov	r2, #184	@ 0xb8
    2608:	mov	r1, #0
    260c:	mov	r0, sp
    2610:	bl	1068 <memset@plt>
    2614:	ldr	r3, [r5, #88]	@ 0x58
    2618:	mov	r1, sp
    261c:	ldr	r0, [r5, #64]	@ 0x40
    2620:	lsr	r2, r3, #2
    2624:	and	r3, r3, #3
    2628:	str	r2, [sp, #172]	@ 0xac
    262c:	str	r3, [sp, #176]	@ 0xb0
    2630:	bl	22e8 <DispGetScreenHeight+0x58>
    2634:	ldr	r3, [r4]
    2638:	mov	r1, sp
    263c:	ldr	r0, [r5, #64]	@ 0x40
    2640:	str	r3, [r5, #104]	@ 0x68
    2644:	ldr	r3, [r4, #4]
    2648:	str	r3, [r5, #108]	@ 0x6c
    264c:	ldr	r3, [r4, #8]
    2650:	str	r3, [r5, #112]	@ 0x70
    2654:	ldr	r3, [r4, #12]
    2658:	str	r3, [r5, #116]	@ 0x74
    265c:	ldr	r3, [r4]
    2660:	str	r3, [sp, #8]
    2664:	ldr	r3, [r4, #4]
    2668:	str	r3, [sp, #12]
    266c:	ldr	r3, [r4, #8]
    2670:	str	r3, [sp, #16]
    2674:	ldr	r3, [r4, #12]
    2678:	str	r3, [sp, #20]
    267c:	bl	22f4 <DispGetScreenHeight+0x64>
    2680:	add	sp, sp, #184	@ 0xb8
    2684:	pop	{r4, r5, r6, pc}

00002688 <DispSetZorder>:
    2688:	push	{r4, r5, r6, lr}
    268c:	mov	r4, r0
    2690:	sub	sp, sp, #184	@ 0xb8
    2694:	mov	r5, r1
    2698:	mov	r2, #184	@ 0xb8
    269c:	mov	r1, #0
    26a0:	mov	r0, sp
    26a4:	mov	r6, sp
    26a8:	bl	1068 <memset@plt>
    26ac:	ldr	r3, [r4, #88]	@ 0x58
    26b0:	mov	r1, sp
    26b4:	str	r5, [r4, #100]	@ 0x64
    26b8:	lsr	r2, r3, #2
    26bc:	and	r3, r3, #3
    26c0:	ldr	r0, [r4, #64]	@ 0x40
    26c4:	str	r2, [sp, #172]	@ 0xac
    26c8:	str	r3, [sp, #176]	@ 0xb0
    26cc:	bl	22e8 <DispGetScreenHeight+0x58>
    26d0:	cmp	r5, #1
    26d4:	beq	2700 <DispSetZorder+0x78>
    26d8:	cmp	r5, #2
    26dc:	beq	270c <DispSetZorder+0x84>
    26e0:	cmp	r5, #0
    26e4:	moveq	r3, #11
    26e8:	beq	2704 <DispSetZorder+0x7c>
    26ec:	ldr	r0, [r4, #64]	@ 0x40
    26f0:	mov	r1, r6
    26f4:	bl	22f4 <DispGetScreenHeight+0x64>
    26f8:	add	sp, sp, #184	@ 0xb8
    26fc:	pop	{r4, r5, r6, pc}
    2700:	mov	r3, #5
    2704:	strb	r3, [sp, #4]
    2708:	b	26ec <DispSetZorder+0x64>
    270c:	mov	r3, #0
    2710:	b	2704 <DispSetZorder+0x7c>
    2714:	cmp	r2, #0
    2718:	cmpne	r1, #0
    271c:	push	{r4, lr}
    2720:	moveq	r4, #1
    2724:	movne	r4, #0
    2728:	cmp	r0, #0
    272c:	orreq	r4, r4, #1
    2730:	cmp	r4, #0
    2734:	mvnne	r4, #0
    2738:	bne	2760 <DispSetZorder+0xd8>
    273c:	mov	lr, r3
    2740:	mov	ip, r2
    2744:	cmp	lr, #1
    2748:	mov	r2, r0
    274c:	mov	r3, r1
    2750:	ldm	ip, {r0, r1}
    2754:	beq	2768 <DispSetZorder+0xe0>
    2758:	cmp	lr, #3
    275c:	beq	2770 <DispSetZorder+0xe8>
    2760:	mov	r0, r4
    2764:	pop	{r4, pc}
    2768:	bl	10a4 <nv_rotage90@plt>
    276c:	b	2760 <DispSetZorder+0xd8>
    2770:	bl	fd8 <nv_rotage270@plt>
    2774:	b	2760 <DispSetZorder+0xd8>

00002778 <DispFreeVideoMem>:
    2778:	push	{r4, r5, r6, lr}
    277c:	mov	r3, #48	@ 0x30
    2780:	ldr	r4, [r0, #88]	@ 0x58
    2784:	mov	r5, r0
    2788:	ldr	r2, [r0, #120]	@ 0x78
    278c:	lsr	r4, r4, #2
    2790:	mla	r3, r3, r4, r0
    2794:	ldr	r2, [r2, #16]
    2798:	add	r4, r4, #18
    279c:	ldr	r0, [r3, #132]	@ 0x84
    27a0:	blx	r2
    27a4:	mov	r0, #0
    27a8:	str	r0, [r5, r4, lsl #2]
    27ac:	pop	{r4, r5, r6, pc}

000027b0 <DispWriteData>:
    27b0:	push	{r4, r5, r6, r7, r8, r9, sl, fp, lr}
    27b4:	mov	r5, r0
    27b8:	subs	r0, r1, #0
    27bc:	sub	sp, sp, #68	@ 0x44
    27c0:	beq	29e8 <DispWriteData+0x238>
    27c4:	ldmib	r3, {sl, lr}
    27c8:	cmp	lr, #0
    27cc:	cmpne	sl, #0
    27d0:	beq	29e8 <DispWriteData+0x238>
    27d4:	ldr	r1, [r3, #20]
    27d8:	cmp	r1, #0
    27dc:	beq	29e8 <DispWriteData+0x238>
    27e0:	ldr	fp, [r3, #24]
    27e4:	cmp	fp, #0
    27e8:	beq	29e8 <DispWriteData+0x238>
    27ec:	ldr	ip, [r3, #28]
    27f0:	vmov.f32	s15, #0	@ 0x40000000  2.0
    27f4:	vmov.f32	s14, #120	@ 0x3fc00000  1.5
    27f8:	cmp	ip, #14
    27fc:	mul	r4, lr, sl
    2800:	vmoveq.f32	s14, s15
    2804:	vmov	s15, r4
    2808:	str	r4, [sp, #4]
    280c:	vcvt.f32.u32	s15, s15
    2810:	vmul.f32	s15, s15, s14
    2814:	vcvt.u32.f32	s15, s15
    2818:	vmov	r6, s15
    281c:	cmp	r6, r2
    2820:	bhi	29e8 <DispWriteData+0x238>
    2824:	ldr	r7, [r5, #88]	@ 0x58
    2828:	lsr	r7, r7, #2
    282c:	add	r2, r5, r7, lsl #2
    2830:	ldr	r4, [r2, #72]	@ 0x48
    2834:	cmp	r4, #0
    2838:	beq	29e8 <DispWriteData+0x238>
    283c:	mov	r4, r3
    2840:	mov	r8, #48	@ 0x30
    2844:	ldr	r3, [r2, #80]	@ 0x50
    2848:	add	r9, sp, #32
    284c:	vmov.i32	q8, #0	@ 0x00000000
    2850:	cmp	r3, #1
    2854:	moveq	r3, #24
    2858:	movne	r3, #0
    285c:	mla	r3, r8, r7, r3
    2860:	vst1.8	{d16-d17}, [r9 :64]
    2864:	add	r3, r5, r3
    2868:	vstr	d16, [r9, #16]
    286c:	ldr	r8, [r3, #132]	@ 0x84
    2870:	ldr	r7, [r3, #128]	@ 0x80
    2874:	movne	r3, #1
    2878:	moveq	r3, #0
    287c:	str	r3, [r2, #80]	@ 0x50
    2880:	ldr	r3, [r5, #96]	@ 0x60
    2884:	vstr	d16, [r9, #24]
    2888:	cmp	r3, #3
    288c:	addls	pc, pc, r3, lsl #2
    2890:	b	2908 <DispWriteData+0x158>
    2894:	b	28a4 <DispWriteData+0xf4>
    2898:	b	2978 <DispWriteData+0x1c8>
    289c:	b	28a4 <DispWriteData+0xf4>
    28a0:	b	28a4 <DispWriteData+0xf4>
    28a4:	ldr	r3, [r5, #92]	@ 0x5c
    28a8:	bic	r2, r3, #2
    28ac:	cmp	r2, #1
    28b0:	bne	29a8 <DispWriteData+0x1f8>
    28b4:	cmp	ip, #14
    28b8:	bne	2998 <DispWriteData+0x1e8>
    28bc:	ldr	r0, [pc, #300]	@ 29f0 <DispWriteData+0x240>
    28c0:	add	r0, pc, r0
    28c4:	bl	ffc <puts@plt>
    28c8:	ldr	r3, [r4, #8]
    28cc:	str	r3, [sp, #32]
    28d0:	ldr	r3, [r4, #4]
    28d4:	str	r3, [sp, #36]	@ 0x24
    28d8:	ldr	r3, [r4, #12]
    28dc:	str	r3, [sp, #40]	@ 0x28
    28e0:	ldr	r3, [r4, #16]
    28e4:	str	r3, [sp, #44]	@ 0x2c
    28e8:	ldr	r3, [r4, #24]
    28ec:	str	r3, [sp, #48]	@ 0x30
    28f0:	ldr	r3, [r4, #20]
    28f4:	str	r3, [sp, #52]	@ 0x34
    28f8:	ldr	r3, [r4, #28]
    28fc:	str	r3, [sp, #56]	@ 0x38
    2900:	ldr	r3, [r4, #32]
    2904:	str	r3, [sp, #60]	@ 0x3c
    2908:	ldr	r3, [r5, #120]	@ 0x78
    290c:	mov	r1, r6
    2910:	mov	r0, r8
    2914:	ldr	r3, [r3, #20]
    2918:	blx	r3
    291c:	ldr	r3, [sp, #56]	@ 0x38
    2920:	mov	r2, r9
    2924:	str	r7, [sp, #20]
    2928:	ldr	r1, [r5, #88]	@ 0x58
    292c:	cmp	r3, #4
    2930:	ldr	r3, [sp, #4]
    2934:	ldr	r0, [r5, #64]	@ 0x40
    2938:	add	r7, r7, r3
    293c:	lsr	r3, r3, #2
    2940:	addeq	r3, r3, r7
    2944:	addne	r3, r3, r7
    2948:	streq	r7, [sp, #28]
    294c:	streq	r3, [sp, #24]
    2950:	strne	r7, [sp, #24]
    2954:	strne	r3, [sp, #28]
    2958:	bl	2300 <DispGetScreenHeight+0x70>
    295c:	ldr	r1, [r5, #88]	@ 0x58
    2960:	add	r2, sp, #8
    2964:	ldr	r0, [r5, #64]	@ 0x40
    2968:	bl	2448 <DispGetScreenHeight+0x1b8>
    296c:	mov	r0, #0
    2970:	add	sp, sp, #68	@ 0x44
    2974:	pop	{r4, r5, r6, r7, r8, r9, sl, fp, pc}
    2978:	ldr	r3, [r5, #92]	@ 0x5c
    297c:	bic	r2, r3, #2
    2980:	cmp	r2, #1
    2984:	bne	29a8 <DispWriteData+0x1f8>
    2988:	cmp	ip, #14
    298c:	ldreq	r0, [pc, #96]	@ 29f4 <DispWriteData+0x244>
    2990:	addeq	r0, pc, r0
    2994:	beq	28c4 <DispWriteData+0x114>
    2998:	add	r2, r4, #4
    299c:	mov	r1, r8
    29a0:	bl	2714 <DispSetZorder+0x8c>
    29a4:	b	28c8 <DispWriteData+0x118>
    29a8:	ldr	r3, [r4, #12]
    29ac:	mov	r2, r6
    29b0:	str	r1, [sp, #48]	@ 0x30
    29b4:	mov	r1, r0
    29b8:	str	r3, [sp, #40]	@ 0x28
    29bc:	mov	r0, r8
    29c0:	ldr	r3, [r4, #16]
    29c4:	str	sl, [sp, #32]
    29c8:	str	r3, [sp, #44]	@ 0x2c
    29cc:	ldr	r3, [r4, #32]
    29d0:	str	lr, [sp, #36]	@ 0x24
    29d4:	str	fp, [sp, #52]	@ 0x34
    29d8:	str	ip, [sp, #56]	@ 0x38
    29dc:	str	r3, [sp, #60]	@ 0x3c
    29e0:	bl	ff0 <memcpy@plt>
    29e4:	b	2908 <DispWriteData+0x158>
    29e8:	mvn	r0, #0
    29ec:	b	2970 <DispWriteData+0x1c0>
    29f0:	andeq	r0, r0, r7, asr fp
    29f4:	andeq	r0, r0, r7, lsl #21

000029f8 <DispAllocateVideoMem>:
    29f8:	push	{r4, r5, r6, r7, r8, lr}
    29fc:	mov	r5, r0
    2a00:	ldmib	r1, {r3, r4}
    2a04:	ldr	r2, [r1, #28]
    2a08:	mul	r4, r4, r3
    2a0c:	vpush	{d8}
    2a10:	vmov	s14, r4
    2a14:	vmov.f32	s16, #0	@ 0x40000000  2.0
    2a18:	cmp	r2, #14
    2a1c:	vmov.f32	s15, #120	@ 0x3fc00000  1.5
    2a20:	ldr	r3, [r0, #120]	@ 0x78
    2a24:	vmoveq.f32	s15, s16
    2a28:	vcvt.f32.u32	s16, s14
    2a2c:	ldr	r3, [r3, #12]
    2a30:	vmul.f32	s16, s16, s15
    2a34:	vadd.f32	s15, s16, s16
    2a38:	vcvt.u32.f32	s15, s15
    2a3c:	vmov	r0, s15
    2a40:	blx	r3
    2a44:	ldr	r3, [r5, #120]	@ 0x78
    2a48:	mov	r6, r0
    2a4c:	ldr	r3, [r3, #24]
    2a50:	blx	r3
    2a54:	cmp	r0, #0
    2a58:	cmpne	r6, #0
    2a5c:	moveq	lr, #1
    2a60:	movne	lr, #0
    2a64:	mvneq	r0, #0
    2a68:	beq	2ad8 <DispAllocateVideoMem+0xe0>
    2a6c:	ldr	ip, [r5, #88]	@ 0x58
    2a70:	mov	r3, #48	@ 0x30
    2a74:	vcvt.u32.f32	s15, s16
    2a78:	lsr	ip, ip, #2
    2a7c:	mla	r3, r3, ip, r5
    2a80:	add	r2, r0, r4
    2a84:	add	ip, ip, #18
    2a88:	lsr	r7, r4, #2
    2a8c:	vmov	r1, s15
    2a90:	str	r2, [r3, #140]	@ 0x8c
    2a94:	add	r2, r2, r7
    2a98:	str	r2, [r3, #144]	@ 0x90
    2a9c:	add	r2, r0, r1
    2aa0:	str	r2, [r3, #152]	@ 0x98
    2aa4:	str	r2, [r3, #160]	@ 0xa0
    2aa8:	add	r2, r4, r2
    2aac:	str	r0, [r3, #128]	@ 0x80
    2ab0:	str	r0, [r3, #136]	@ 0x88
    2ab4:	mov	r0, lr
    2ab8:	str	r2, [r3, #164]	@ 0xa4
    2abc:	add	r1, r6, r1
    2ac0:	add	r2, r7, r2
    2ac4:	str	r6, [r3, #132]	@ 0x84
    2ac8:	str	r1, [r3, #156]	@ 0x9c
    2acc:	str	r2, [r3, #168]	@ 0xa8
    2ad0:	mov	r3, #1
    2ad4:	str	r3, [r5, ip, lsl #2]
    2ad8:	vpop	{d8}
    2adc:	pop	{r4, r5, r6, r7, r8, pc}

00002ae0 <DispDequeue>:
    2ae0:	ldr	r3, [r0, #88]	@ 0x58
    2ae4:	lsr	r3, r3, #2
    2ae8:	add	r2, r0, r3, lsl #2
    2aec:	ldr	ip, [r2, #72]	@ 0x48
    2af0:	cmp	ip, #0
    2af4:	beq	2b3c <DispDequeue+0x5c>
    2af8:	ldr	ip, [r2, #80]	@ 0x50
    2afc:	push	{lr}		@ (str lr, [sp, #-4]!)
    2b00:	cmp	ip, #1
    2b04:	moveq	ip, #24
    2b08:	movne	ip, #0
    2b0c:	mov	lr, #48	@ 0x30
    2b10:	mla	r3, lr, r3, ip
    2b14:	add	r0, r0, r3
    2b18:	ldr	r3, [r0, #132]	@ 0x84
    2b1c:	ldr	ip, [r0, #128]	@ 0x80
    2b20:	movne	r0, #1
    2b24:	moveq	r0, #0
    2b28:	str	r0, [r2, #80]	@ 0x50
    2b2c:	mov	r0, #0
    2b30:	stm	r1, {r0, ip}
    2b34:	str	r3, [r1, #8]
    2b38:	pop	{pc}		@ (ldr pc, [sp], #4)
    2b3c:	mvn	r0, #0
    2b40:	bx	lr

00002b44 <DispSetIoctl>:
    2b44:	vmov.i32	q8, #0	@ 0x00000000
    2b48:	push	{r0, r1, r2, r3, r4, lr}
    2b4c:	mov	r2, sp
    2b50:	ldr	r0, [r0, #64]	@ 0x40
    2b54:	vst1.8	{d16-d17}, [sp :64]
    2b58:	bl	fa8 <ioctl@plt>
    2b5c:	cmp	r0, #0
    2b60:	mvnlt	r0, #1
    2b64:	add	sp, sp, #20
    2b68:	pop	{pc}		@ (ldr pc, [sp], #4)

00002b6c <DispQueueToDisplay>:
    2b6c:	push	{r4, r5, r6, r7, r8, lr}
    2b70:	sub	sp, sp, #56	@ 0x38
    2b74:	ldr	r8, [r2, #4]
    2b78:	ldr	r7, [r2, #8]
    2b7c:	ldr	lr, [r2, #28]
    2b80:	vmov.f32	s15, #0	@ 0x40000000  2.0
    2b84:	vmov.f32	s14, #120	@ 0x3fc00000  1.5
    2b88:	cmp	lr, #14
    2b8c:	mul	r4, r7, r8
    2b90:	vmoveq.f32	s14, s15
    2b94:	vmov	s15, r4
    2b98:	vcvt.f32.u32	s15, s15
    2b9c:	vmul.f32	s15, s15, s14
    2ba0:	vcvt.u32.f32	s15, s15
    2ba4:	vmov	ip, s15
    2ba8:	cmp	ip, r1
    2bac:	mvnhi	r0, #0
    2bb0:	bhi	2c44 <DispQueueToDisplay+0xd8>
    2bb4:	str	r8, [sp, #24]
    2bb8:	mov	r5, r3
    2bbc:	ldr	r3, [r2, #12]
    2bc0:	mov	r6, r0
    2bc4:	str	r7, [sp, #28]
    2bc8:	str	r3, [sp, #32]
    2bcc:	ldr	r3, [r2, #16]
    2bd0:	str	lr, [sp, #48]	@ 0x30
    2bd4:	str	r3, [sp, #36]	@ 0x24
    2bd8:	ldr	r3, [r2, #20]
    2bdc:	str	r3, [sp, #40]	@ 0x28
    2be0:	ldr	r3, [r2, #24]
    2be4:	str	r3, [sp, #44]	@ 0x2c
    2be8:	ldr	r3, [r2, #32]
    2bec:	str	r3, [sp, #52]	@ 0x34
    2bf0:	ldr	r3, [r5]
    2bf4:	cmp	r3, #1
    2bf8:	bne	2c4c <DispQueueToDisplay+0xe0>
    2bfc:	ldr	r3, [r5, #12]
    2c00:	cmp	lr, #4
    2c04:	ldr	r2, [r5, #16]
    2c08:	str	r3, [sp, #12]
    2c0c:	ldr	r3, [r5, #20]
    2c10:	streq	r2, [sp, #20]
    2c14:	streq	r3, [sp, #16]
    2c18:	strne	r2, [sp, #16]
    2c1c:	strne	r3, [sp, #20]
    2c20:	ldr	r1, [r6, #88]	@ 0x58
    2c24:	add	r2, sp, #24
    2c28:	ldr	r0, [r6, #64]	@ 0x40
    2c2c:	bl	2300 <DispGetScreenHeight+0x70>
    2c30:	ldr	r1, [r6, #88]	@ 0x58
    2c34:	mov	r2, sp
    2c38:	ldr	r0, [r6, #64]	@ 0x40
    2c3c:	bl	2448 <DispGetScreenHeight+0x1b8>
    2c40:	mov	r0, #0
    2c44:	add	sp, sp, #56	@ 0x38
    2c48:	pop	{r4, r5, r6, r7, r8, pc}
    2c4c:	ldr	r3, [r0, #120]	@ 0x78
    2c50:	vmov	r1, s15
    2c54:	ldr	r3, [r3, #20]
    2c58:	ldr	r0, [r5, #8]
    2c5c:	blx	r3
    2c60:	ldr	r3, [r5, #4]
    2c64:	ldr	r2, [sp, #48]	@ 0x30
    2c68:	str	r3, [sp, #12]
    2c6c:	add	r3, r4, r3
    2c70:	cmp	r2, #4
    2c74:	lsr	r4, r4, #2
    2c78:	addeq	r4, r4, r3
    2c7c:	addne	r4, r4, r3
    2c80:	streq	r3, [sp, #20]
    2c84:	streq	r4, [sp, #16]
    2c88:	strne	r3, [sp, #16]
    2c8c:	strne	r4, [sp, #20]
    2c90:	b	2c20 <DispQueueToDisplay+0xb4>

00002c94 <LayerRequest>:
    2c94:	ldr	r2, [pc, #104]	@ 2d04 <LayerRequest+0x70>
    2c98:	mov	r3, #0
    2c9c:	ldr	ip, [pc, #100]	@ 2d08 <LayerRequest+0x74>
    2ca0:	add	r2, pc, r2
    2ca4:	push	{r4, lr}
    2ca8:	ldr	lr, [r2, ip]
    2cac:	add	r4, lr, r3, lsl #2
    2cb0:	mov	r2, #0
    2cb4:	ldr	ip, [r4, r2, lsl #4]
    2cb8:	tst	ip, #1
    2cbc:	bne	2ce8 <LayerRequest+0x54>
    2cc0:	add	r4, r3, r2, lsl #2
    2cc4:	orr	ip, ip, #1
    2cc8:	str	ip, [lr, r4, lsl #2]
    2ccc:	cmp	r2, #3
    2cd0:	cmpeq	r3, #4
    2cd4:	strne	r2, [r0]
    2cd8:	addne	r0, r3, r2, lsl #2
    2cdc:	mvneq	r0, #0
    2ce0:	strne	r3, [r1]
    2ce4:	pop	{r4, pc}
    2ce8:	add	r2, r2, #1
    2cec:	cmp	r2, #3
    2cf0:	bne	2cb4 <LayerRequest+0x20>
    2cf4:	add	r3, r3, #1
    2cf8:	cmp	r3, #4
    2cfc:	bne	2cac <LayerRequest+0x18>
    2d00:	b	2ccc <LayerRequest+0x38>
    2d04:	andeq	r1, r1, r4, ror r2
    2d08:	andeq	r0, r0, r4, lsl #1

00002d0c <DispInit>:
    2d0c:	push	{r4, r5, r6, r7, r8, r9, sl, fp, lr}
    2d10:	mov	r4, r0
    2d14:	ldr	r0, [pc, #296]	@ 2e44 <DispInit+0x138>
    2d18:	sub	sp, sp, #212	@ 0xd4
    2d1c:	mov	r7, r1
    2d20:	mov	r1, #2
    2d24:	add	r0, pc, r0
    2d28:	mov	r8, r2
    2d2c:	mov	r5, r3
    2d30:	bl	10b0 <open@plt>
    2d34:	str	r0, [r4, #64]	@ 0x40
    2d38:	cmp	r0, #0
    2d3c:	blt	2e38 <DispInit+0x12c>
    2d40:	vmov.i32	q8, #0	@ 0x00000000
    2d44:	add	r6, sp, #8
    2d48:	mov	r1, #7
    2d4c:	mov	r2, r6
    2d50:	vst1.8	{d16-d17}, [r6 :64]
    2d54:	bl	fa8 <ioctl@plt>
    2d58:	mov	fp, r0
    2d5c:	mov	r2, r6
    2d60:	ldr	r0, [r4, #64]	@ 0x40
    2d64:	mov	r1, #8
    2d68:	add	r6, sp, #24
    2d6c:	bl	fa8 <ioctl@plt>
    2d70:	mov	sl, r0
    2d74:	mov	r2, #184	@ 0xb8
    2d78:	mov	r1, #0
    2d7c:	mov	r0, r6
    2d80:	bl	1068 <memset@plt>
    2d84:	add	r1, sp, #4
    2d88:	mov	r0, sp
    2d8c:	bl	fcc <LayerRequest@plt>
    2d90:	ldr	r1, [sp]
    2d94:	mov	r3, #0
    2d98:	str	r3, [sp, #32]
    2d9c:	mov	r9, r0
    2da0:	str	r3, [sp, #36]	@ 0x24
    2da4:	mvn	r0, #127	@ 0x7f
    2da8:	str	r3, [sp, #24]
    2dac:	strb	r3, [sp, #29]
    2db0:	str	r3, [sp, #176]	@ 0xb0
    2db4:	str	r3, [sp, #180]	@ 0xb4
    2db8:	ldr	r3, [r5, #12]
    2dbc:	ldr	r2, [sp, #4]
    2dc0:	str	r1, [sp, #196]	@ 0xc4
    2dc4:	cmp	r3, #720	@ 0x2d0
    2dc8:	str	r2, [sp, #200]	@ 0xc8
    2dcc:	movcc	r3, #0
    2dd0:	strb	r0, [sp, #30]
    2dd4:	movcs	r3, #1
    2dd8:	add	r2, r2, r1, lsl #2
    2ddc:	mov	r1, r6
    2de0:	ldr	r0, [r4, #64]	@ 0x40
    2de4:	str	r3, [sp, #120]	@ 0x78
    2de8:	strb	r2, [sp, #28]
    2dec:	strb	r7, [sp, #192]	@ 0xc0
    2df0:	str	fp, [sp, #40]	@ 0x28
    2df4:	str	sl, [sp, #44]	@ 0x2c
    2df8:	bl	22f4 <DispGetScreenHeight+0x64>
    2dfc:	ldr	r3, [r5]
    2e00:	str	r9, [r4, #88]	@ 0x58
    2e04:	str	r3, [r4, #104]	@ 0x68
    2e08:	ldr	r3, [r5, #4]
    2e0c:	str	r7, [r4, #68]	@ 0x44
    2e10:	str	r3, [r4, #108]	@ 0x6c
    2e14:	ldr	r3, [r5, #8]
    2e18:	str	r8, [r4, #92]	@ 0x5c
    2e1c:	str	r3, [r4, #112]	@ 0x70
    2e20:	ldr	r3, [r5, #12]
    2e24:	str	r3, [r4, #116]	@ 0x74
    2e28:	bl	1050 <GetMemAdapterOpsS@plt>
    2e2c:	str	r0, [r4, #120]	@ 0x78
    2e30:	ldr	r3, [r0]
    2e34:	blx	r3
    2e38:	mov	r0, #0
    2e3c:	add	sp, sp, #212	@ 0xd4
    2e40:	pop	{r4, r5, r6, r7, r8, r9, sl, fp, pc}
    2e44:	andeq	r0, r0, r2, lsl r7

00002e48 <LayerClose>:
    2e48:	push	{r4, r5, r6, lr}
    2e4c:	mov	r5, r1
    2e50:	sub	sp, sp, #184	@ 0xb8
    2e54:	mov	r6, r0
    2e58:	mov	r2, #184	@ 0xb8
    2e5c:	mov	r1, #0
    2e60:	mov	r0, sp
    2e64:	bl	1068 <memset@plt>
    2e68:	lsr	r3, r5, #2
    2e6c:	mov	r1, sp
    2e70:	str	r3, [sp, #172]	@ 0xac
    2e74:	and	r5, r5, #3
    2e78:	str	r5, [sp, #176]	@ 0xb0
    2e7c:	mov	r0, r6
    2e80:	bl	22e8 <DispGetScreenHeight+0x58>
    2e84:	mov	r3, #0
    2e88:	mov	r1, sp
    2e8c:	strb	r3, [sp, #168]	@ 0xa8
    2e90:	mov	r0, r6
    2e94:	bl	22f4 <DispGetScreenHeight+0x64>
    2e98:	add	sp, sp, #184	@ 0xb8
    2e9c:	pop	{r4, r5, r6, pc}

00002ea0 <LayerRelease>:
    2ea0:	push	{r4, r5, r6, lr}
    2ea4:	mov	r4, r1
    2ea8:	ldr	r5, [pc, #36]	@ 2ed4 <LayerRelease+0x34>
    2eac:	bl	102c <LayerClose@plt>
    2eb0:	cmp	r0, #0
    2eb4:	add	r5, pc, r5
    2eb8:	popne	{r4, r5, r6, pc}
    2ebc:	ldr	r3, [pc, #20]	@ 2ed8 <LayerRelease+0x38>
    2ec0:	ldr	r3, [r5, r3]
    2ec4:	ldr	r2, [r3, r4, lsl #2]
    2ec8:	cmp	r2, #0
    2ecc:	strne	r0, [r3, r4, lsl #2]
    2ed0:	pop	{r4, r5, r6, pc}
    2ed4:	andeq	r1, r1, r0, rrx
    2ed8:	andeq	r0, r0, r4, lsl #1

00002edc <DispDeinit>:
    2edc:	push	{r4, r5, r6, lr}
    2ee0:	mov	r4, r0
    2ee4:	ldr	r1, [r0, #88]	@ 0x58
    2ee8:	ldr	r0, [r0, #64]	@ 0x40
    2eec:	bl	105c <LayerRelease@plt>
    2ef0:	ldr	r0, [r4, #64]	@ 0x40
    2ef4:	bl	10d4 <close@plt>
    2ef8:	subs	r5, r0, #0
    2efc:	bne	2f0c <DispDeinit+0x30>
    2f00:	ldr	r3, [r4, #120]	@ 0x78
    2f04:	ldr	r3, [r3, #4]
    2f08:	blx	r3
    2f0c:	mov	r0, r5
    2f10:	pop	{r4, r5, r6, pc}

00002f14 <disp_layer_on>:
    2f14:	vmov.i32	q8, #0	@ 0x00000000
    2f18:	push	{r0, r1, r2, r3, r4, lr}
    2f1c:	mov	r2, sp
    2f20:	lsr	r1, r1, #2
    2f24:	vst1.8	{d16-d17}, [sp :64]
    2f28:	str	r1, [sp, #4]
    2f2c:	mov	r1, #64	@ 0x40
    2f30:	bl	fa8 <ioctl@plt>
    2f34:	orr	r0, r0, r0, asr #31
    2f38:	add	sp, sp, #20
    2f3c:	pop	{pc}		@ (ldr pc, [sp], #4)

00002f40 <disp_layer_off>:
    2f40:	vmov.i32	q8, #0	@ 0x00000000
    2f44:	push	{r0, r1, r2, r3, r4, lr}
    2f48:	mov	r2, sp
    2f4c:	lsr	r1, r1, #2
    2f50:	vst1.8	{d16-d17}, [sp :64]
    2f54:	str	r1, [sp, #4]
    2f58:	mov	r1, #65	@ 0x41
    2f5c:	bl	fa8 <ioctl@plt>
    2f60:	orr	r0, r0, r0, asr #31
    2f64:	add	sp, sp, #20
    2f68:	pop	{pc}		@ (ldr pc, [sp], #4)

00002f6c <CreateVideoOutport>:
    2f6c:	push	{r4, lr}
    2f70:	mov	r0, #220	@ 0xdc
    2f74:	ldr	r4, [pc, #208]	@ 304c <CreateVideoOutport+0xe0>
    2f78:	bl	1014 <malloc@plt>
    2f7c:	cmp	r0, #0
    2f80:	add	r4, pc, r4
    2f84:	popeq	{r4, pc}
    2f88:	ldr	r3, [pc, #192]	@ 3050 <CreateVideoOutport+0xe4>
    2f8c:	ldr	r3, [r4, r3]
    2f90:	str	r3, [r0]
    2f94:	ldr	r3, [pc, #184]	@ 3054 <CreateVideoOutport+0xe8>
    2f98:	ldr	r3, [r4, r3]
    2f9c:	str	r3, [r0, #4]
    2fa0:	ldr	r3, [pc, #176]	@ 3058 <CreateVideoOutport+0xec>
    2fa4:	ldr	r3, [r4, r3]
    2fa8:	str	r3, [r0, #8]
    2fac:	ldr	r3, [pc, #168]	@ 305c <CreateVideoOutport+0xf0>
    2fb0:	ldr	r3, [r4, r3]
    2fb4:	str	r3, [r0, #12]
    2fb8:	ldr	r3, [pc, #160]	@ 3060 <CreateVideoOutport+0xf4>
    2fbc:	ldr	r3, [r4, r3]
    2fc0:	str	r3, [r0, #16]
    2fc4:	ldr	r3, [pc, #152]	@ 3064 <CreateVideoOutport+0xf8>
    2fc8:	ldr	r3, [r4, r3]
    2fcc:	str	r3, [r0, #20]
    2fd0:	ldr	r3, [pc, #144]	@ 3068 <CreateVideoOutport+0xfc>
    2fd4:	ldr	r3, [r4, r3]
    2fd8:	str	r3, [r0, #24]
    2fdc:	ldr	r3, [pc, #136]	@ 306c <CreateVideoOutport+0x100>
    2fe0:	ldr	r3, [r4, r3]
    2fe4:	str	r3, [r0, #28]
    2fe8:	ldr	r3, [pc, #128]	@ 3070 <CreateVideoOutport+0x104>
    2fec:	ldr	r3, [r4, r3]
    2ff0:	str	r3, [r0, #40]	@ 0x28
    2ff4:	ldr	r3, [pc, #120]	@ 3074 <CreateVideoOutport+0x108>
    2ff8:	ldr	r3, [r4, r3]
    2ffc:	str	r3, [r0, #44]	@ 0x2c
    3000:	ldr	r3, [pc, #112]	@ 3078 <CreateVideoOutport+0x10c>
    3004:	ldr	r3, [r4, r3]
    3008:	str	r3, [r0, #32]
    300c:	ldr	r3, [pc, #104]	@ 307c <CreateVideoOutport+0x110>
    3010:	ldr	r3, [r4, r3]
    3014:	str	r3, [r0, #36]	@ 0x24
    3018:	ldr	r3, [pc, #96]	@ 3080 <CreateVideoOutport+0x114>
    301c:	ldr	r3, [r4, r3]
    3020:	str	r3, [r0, #48]	@ 0x30
    3024:	ldr	r3, [pc, #88]	@ 3084 <CreateVideoOutport+0x118>
    3028:	ldr	r3, [r4, r3]
    302c:	str	r3, [r0, #52]	@ 0x34
    3030:	ldr	r3, [pc, #80]	@ 3088 <CreateVideoOutport+0x11c>
    3034:	ldr	r3, [r4, r3]
    3038:	str	r3, [r0, #56]	@ 0x38
    303c:	ldr	r3, [pc, #72]	@ 308c <CreateVideoOutport+0x120>
    3040:	ldr	r3, [r4, r3]
    3044:	str	r3, [r0, #60]	@ 0x3c
    3048:	pop	{r4, pc}
    304c:	muleq	r1, r4, pc	@ <UNPREDICTABLE>
    3050:	strheq	r0, [r0], -r8
    3054:	strheq	r0, [r0], -r4
    3058:	muleq	r0, r8, r0
    305c:	ldrdeq	r0, [r0], -r0	@ <UNPREDICTABLE>
    3060:	andeq	r0, r0, r4, asr #1
    3064:	ldrdeq	r0, [r0], -r8
    3068:	andeq	r0, r0, r0, ror #1
    306c:	andeq	r0, r0, r8, lsl #1
    3070:	andeq	r0, r0, r0, asr #1
    3074:	andeq	r0, r0, r0, lsr #1
    3078:	andeq	r0, r0, r0, lsl #1
    307c:	muleq	r0, r4, r0
    3080:	andeq	r0, r0, ip, ror r0
    3084:	andeq	r0, r0, ip, lsl #1
    3088:	andeq	r0, r0, r8, ror r0
    308c:	strheq	r0, [r0], -ip

00003090 <DestroyVideoOutport>:
    3090:	cmp	r0, #0
    3094:	bxeq	lr
    3098:	push	{r4, lr}
    309c:	bl	10e0 <free@plt>
    30a0:	pop	{r4, pc}

Disassembly of section .fini:

000030a4 <_fini>:
    30a4:	push	{r0, lr}
    30a8:	pop	{r0, lr}
    30ac:	bx	lr
