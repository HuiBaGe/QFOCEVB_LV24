    .syntax unified
    .cpu cortex-m4
    .fpu fpv4-sp-d16
    .thumb

/*
 * startup_gd32f30x_hd.S -- GD32F30x (HD) 的 GCC 启动文件
 *
 * 作用和 Keil 的启动文件 Firmware/CMSIS/GD/GD32F30x/Source/ARM/startup_gd32f30x_hd.s 相同:
 *   1. 中断向量表 (中断名、顺序与 Keil 版逐项一致)
 *   2. Reset_Handler: 系统时钟 / FPU 初始化 -> .data 搬运 -> .bss 清零 -> C 库初始化 -> main
 *   3. 没在 C 代码里实现的中断, 默认进入 Default_Handler (死循环)
 *
 * 中断服务函数在 gd32f30x_it.c 里实现 (C 函数名 = 下面的向量名), 覆盖这里的弱定义。
 */

    .global g_pfnVectors
    .global Reset_Handler

    /* 弱定义: C 代码里没有同名函数时, 指向 Default_Handler */
    .weak   NMI_Handler
    .thumb_set NMI_Handler, Default_Handler
    .weak   HardFault_Handler
    .thumb_set HardFault_Handler, Default_Handler
    .weak   MemManage_Handler
    .thumb_set MemManage_Handler, Default_Handler
    .weak   BusFault_Handler
    .thumb_set BusFault_Handler, Default_Handler
    .weak   UsageFault_Handler
    .thumb_set UsageFault_Handler, Default_Handler
    .weak   SVC_Handler
    .thumb_set SVC_Handler, Default_Handler
    .weak   DebugMon_Handler
    .thumb_set DebugMon_Handler, Default_Handler
    .weak   PendSV_Handler
    .thumb_set PendSV_Handler, Default_Handler
    .weak   SysTick_Handler
    .thumb_set SysTick_Handler, Default_Handler
    .weak   WWDGT_IRQHandler
    .thumb_set WWDGT_IRQHandler, Default_Handler
    .weak   LVD_IRQHandler
    .thumb_set LVD_IRQHandler, Default_Handler
    .weak   TAMPER_IRQHandler
    .thumb_set TAMPER_IRQHandler, Default_Handler
    .weak   RTC_IRQHandler
    .thumb_set RTC_IRQHandler, Default_Handler
    .weak   FMC_IRQHandler
    .thumb_set FMC_IRQHandler, Default_Handler
    .weak   RCU_CTC_IRQHandler
    .thumb_set RCU_CTC_IRQHandler, Default_Handler
    .weak   EXTI0_IRQHandler
    .thumb_set EXTI0_IRQHandler, Default_Handler
    .weak   EXTI1_IRQHandler
    .thumb_set EXTI1_IRQHandler, Default_Handler
    .weak   EXTI2_IRQHandler
    .thumb_set EXTI2_IRQHandler, Default_Handler
    .weak   EXTI3_IRQHandler
    .thumb_set EXTI3_IRQHandler, Default_Handler
    .weak   EXTI4_IRQHandler
    .thumb_set EXTI4_IRQHandler, Default_Handler
    .weak   DMA0_Channel0_IRQHandler
    .thumb_set DMA0_Channel0_IRQHandler, Default_Handler
    .weak   DMA0_Channel1_IRQHandler
    .thumb_set DMA0_Channel1_IRQHandler, Default_Handler
    .weak   DMA0_Channel2_IRQHandler
    .thumb_set DMA0_Channel2_IRQHandler, Default_Handler
    .weak   DMA0_Channel3_IRQHandler
    .thumb_set DMA0_Channel3_IRQHandler, Default_Handler
    .weak   DMA0_Channel4_IRQHandler
    .thumb_set DMA0_Channel4_IRQHandler, Default_Handler
    .weak   DMA0_Channel5_IRQHandler
    .thumb_set DMA0_Channel5_IRQHandler, Default_Handler
    .weak   DMA0_Channel6_IRQHandler
    .thumb_set DMA0_Channel6_IRQHandler, Default_Handler
    .weak   ADC0_1_IRQHandler
    .thumb_set ADC0_1_IRQHandler, Default_Handler
    .weak   USBD_HP_CAN0_TX_IRQHandler
    .thumb_set USBD_HP_CAN0_TX_IRQHandler, Default_Handler
    .weak   USBD_LP_CAN0_RX0_IRQHandler
    .thumb_set USBD_LP_CAN0_RX0_IRQHandler, Default_Handler
    .weak   CAN0_RX1_IRQHandler
    .thumb_set CAN0_RX1_IRQHandler, Default_Handler
    .weak   CAN0_EWMC_IRQHandler
    .thumb_set CAN0_EWMC_IRQHandler, Default_Handler
    .weak   EXTI5_9_IRQHandler
    .thumb_set EXTI5_9_IRQHandler, Default_Handler
    .weak   TIMER0_BRK_IRQHandler
    .thumb_set TIMER0_BRK_IRQHandler, Default_Handler
    .weak   TIMER0_UP_IRQHandler
    .thumb_set TIMER0_UP_IRQHandler, Default_Handler
    .weak   TIMER0_TRG_CMT_IRQHandler
    .thumb_set TIMER0_TRG_CMT_IRQHandler, Default_Handler
    .weak   TIMER0_Channel_IRQHandler
    .thumb_set TIMER0_Channel_IRQHandler, Default_Handler
    .weak   TIMER1_IRQHandler
    .thumb_set TIMER1_IRQHandler, Default_Handler
    .weak   TIMER2_IRQHandler
    .thumb_set TIMER2_IRQHandler, Default_Handler
    .weak   TIMER3_IRQHandler
    .thumb_set TIMER3_IRQHandler, Default_Handler
    .weak   I2C0_EV_IRQHandler
    .thumb_set I2C0_EV_IRQHandler, Default_Handler
    .weak   I2C0_ER_IRQHandler
    .thumb_set I2C0_ER_IRQHandler, Default_Handler
    .weak   I2C1_EV_IRQHandler
    .thumb_set I2C1_EV_IRQHandler, Default_Handler
    .weak   I2C1_ER_IRQHandler
    .thumb_set I2C1_ER_IRQHandler, Default_Handler
    .weak   SPI0_IRQHandler
    .thumb_set SPI0_IRQHandler, Default_Handler
    .weak   SPI1_IRQHandler
    .thumb_set SPI1_IRQHandler, Default_Handler
    .weak   USART0_IRQHandler
    .thumb_set USART0_IRQHandler, Default_Handler
    .weak   USART1_IRQHandler
    .thumb_set USART1_IRQHandler, Default_Handler
    .weak   USART2_IRQHandler
    .thumb_set USART2_IRQHandler, Default_Handler
    .weak   EXTI10_15_IRQHandler
    .thumb_set EXTI10_15_IRQHandler, Default_Handler
    .weak   RTC_Alarm_IRQHandler
    .thumb_set RTC_Alarm_IRQHandler, Default_Handler
    .weak   USBD_WKUP_IRQHandler
    .thumb_set USBD_WKUP_IRQHandler, Default_Handler
    .weak   TIMER7_BRK_IRQHandler
    .thumb_set TIMER7_BRK_IRQHandler, Default_Handler
    .weak   TIMER7_UP_IRQHandler
    .thumb_set TIMER7_UP_IRQHandler, Default_Handler
    .weak   TIMER7_TRG_CMT_IRQHandler
    .thumb_set TIMER7_TRG_CMT_IRQHandler, Default_Handler
    .weak   TIMER7_Channel_IRQHandler
    .thumb_set TIMER7_Channel_IRQHandler, Default_Handler
    .weak   ADC2_IRQHandler
    .thumb_set ADC2_IRQHandler, Default_Handler
    .weak   EXMC_IRQHandler
    .thumb_set EXMC_IRQHandler, Default_Handler
    .weak   SDIO_IRQHandler
    .thumb_set SDIO_IRQHandler, Default_Handler
    .weak   TIMER4_IRQHandler
    .thumb_set TIMER4_IRQHandler, Default_Handler
    .weak   SPI2_IRQHandler
    .thumb_set SPI2_IRQHandler, Default_Handler
    .weak   UART3_IRQHandler
    .thumb_set UART3_IRQHandler, Default_Handler
    .weak   UART4_IRQHandler
    .thumb_set UART4_IRQHandler, Default_Handler
    .weak   TIMER5_IRQHandler
    .thumb_set TIMER5_IRQHandler, Default_Handler
    .weak   TIMER6_IRQHandler
    .thumb_set TIMER6_IRQHandler, Default_Handler
    .weak   DMA1_Channel0_IRQHandler
    .thumb_set DMA1_Channel0_IRQHandler, Default_Handler
    .weak   DMA1_Channel1_IRQHandler
    .thumb_set DMA1_Channel1_IRQHandler, Default_Handler
    .weak   DMA1_Channel2_IRQHandler
    .thumb_set DMA1_Channel2_IRQHandler, Default_Handler
    .weak   DMA1_Channel3_4_IRQHandler
    .thumb_set DMA1_Channel3_4_IRQHandler, Default_Handler

/* --------------------------------------------------------------------------------
 * 中断向量表
 * 第 0 项 栈顶, 第 1 项 复位向量, 第 2 ~ 15 项 内核异常, 第 16 项起 外设中断 (编号 = 中断号 IRQn + 16)
 * ------------------------------------------------------------------------------- */
    .section  .isr_vector,"a",%progbits
    .type     g_pfnVectors, %object

g_pfnVectors:
    .word     _estack
    .word     Reset_Handler
    .word     NMI_Handler
    .word     HardFault_Handler
    .word     MemManage_Handler
    .word     BusFault_Handler
    .word     UsageFault_Handler
    .word     0
    .word     0
    .word     0
    .word     0
    .word     SVC_Handler
    .word     DebugMon_Handler
    .word     0
    .word     PendSV_Handler
    .word     SysTick_Handler

    /* 外设中断 */
    .word     WWDGT_IRQHandler                  /* 16: 窗口看门狗 */
    .word     LVD_IRQHandler                    /* 17: LVD 通过 EXTI 检测 */
    .word     TAMPER_IRQHandler                 /* 18: 篡改通过 EXTI 检测 */
    .word     RTC_IRQHandler                    /* 19: RTC 通过 EXTI */
    .word     FMC_IRQHandler                    /* 20: Flash 控制器 */
    .word     RCU_CTC_IRQHandler                /* 21: RCU 和 CTC */
    .word     EXTI0_IRQHandler                  /* 22: EXTI 线 0 */
    .word     EXTI1_IRQHandler                  /* 23: EXTI 线 1 */
    .word     EXTI2_IRQHandler                  /* 24: EXTI 线 2 */
    .word     EXTI3_IRQHandler                  /* 25: EXTI 线 3 */
    .word     EXTI4_IRQHandler                  /* 26: EXTI 线 4 */
    .word     DMA0_Channel0_IRQHandler          /* 27: DMA0 通道 0 */
    .word     DMA0_Channel1_IRQHandler          /* 28: DMA0 通道 1 */
    .word     DMA0_Channel2_IRQHandler          /* 29: DMA0 通道 2 */
    .word     DMA0_Channel3_IRQHandler          /* 30: DMA0 通道 3 */
    .word     DMA0_Channel4_IRQHandler          /* 31: DMA0 通道 4 */
    .word     DMA0_Channel5_IRQHandler          /* 32: DMA0 通道 5 */
    .word     DMA0_Channel6_IRQHandler          /* 33: DMA0 通道 6 */
    .word     ADC0_1_IRQHandler                 /* 34: ADC0 和 ADC1 */
    .word     USBD_HP_CAN0_TX_IRQHandler        /* 35: USBD 高优先级和 CAN0 发送 */
    .word     USBD_LP_CAN0_RX0_IRQHandler       /* 36: USBD 低优先级和 CAN0 接收 0 */
    .word     CAN0_RX1_IRQHandler               /* 37: CAN0 接收 1 */
    .word     CAN0_EWMC_IRQHandler              /* 38: CAN0 错误和唤醒 */
    .word     EXTI5_9_IRQHandler                /* 39: EXTI 线 5 ~ 9 */
    .word     TIMER0_BRK_IRQHandler             /* 40: TIMER0 刹车 */
    .word     TIMER0_UP_IRQHandler              /* 41: TIMER0 更新 */
    .word     TIMER0_TRG_CMT_IRQHandler         /* 42: TIMER0 触发和换相 */
    .word     TIMER0_Channel_IRQHandler         /* 43: TIMER0 通道捕获比较 */
    .word     TIMER1_IRQHandler                 /* 44: TIMER1 */
    .word     TIMER2_IRQHandler                 /* 45: TIMER2 */
    .word     TIMER3_IRQHandler                 /* 46: TIMER3 */
    .word     I2C0_EV_IRQHandler                /* 47: I2C0 事件 */
    .word     I2C0_ER_IRQHandler                /* 48: I2C0 错误 */
    .word     I2C1_EV_IRQHandler                /* 49: I2C1 事件 */
    .word     I2C1_ER_IRQHandler                /* 50: I2C1 错误 */
    .word     SPI0_IRQHandler                   /* 51: SPI0 */
    .word     SPI1_IRQHandler                   /* 52: SPI1 */
    .word     USART0_IRQHandler                 /* 53: USART0 */
    .word     USART1_IRQHandler                 /* 54: USART1 */
    .word     USART2_IRQHandler                 /* 55: USART2 */
    .word     EXTI10_15_IRQHandler              /* 56: EXTI 线 10 ~ 15 */
    .word     RTC_Alarm_IRQHandler              /* 57: RTC 闹钟 */
    .word     USBD_WKUP_IRQHandler              /* 58: USBD 唤醒 */
    .word     TIMER7_BRK_IRQHandler             /* 59: TIMER7 刹车 */
    .word     TIMER7_UP_IRQHandler              /* 60: TIMER7 更新 */
    .word     TIMER7_TRG_CMT_IRQHandler         /* 61: TIMER7 触发和换相 */
    .word     TIMER7_Channel_IRQHandler         /* 62: TIMER7 通道捕获比较 */
    .word     ADC2_IRQHandler                   /* 63: ADC2 */
    .word     EXMC_IRQHandler                   /* 64: EXMC */
    .word     SDIO_IRQHandler                   /* 65: SDIO */
    .word     TIMER4_IRQHandler                 /* 66: TIMER4 */
    .word     SPI2_IRQHandler                   /* 67: SPI2 */
    .word     UART3_IRQHandler                  /* 68: UART3 */
    .word     UART4_IRQHandler                  /* 69: UART4 */
    .word     TIMER5_IRQHandler                 /* 70: TIMER5 */
    .word     TIMER6_IRQHandler                 /* 71: TIMER6 */
    .word     DMA1_Channel0_IRQHandler          /* 72: DMA1 通道 0 */
    .word     DMA1_Channel1_IRQHandler          /* 73: DMA1 通道 1 */
    .word     DMA1_Channel2_IRQHandler          /* 74: DMA1 通道 2 */
    .word     DMA1_Channel3_4_IRQHandler        /* 75: DMA1 通道 3 和通道 4 */

    .size     g_pfnVectors, .-g_pfnVectors      /* 16 项内核向量 + 60 项外设向量 = 76 项 × 4 字节 = 304 字节 */

/* --------------------------------------------------------------------------------
 * 复位向量
 * 顺序和 CMSIS 的 GCC 启动文件一致:
 *   1. SystemInit (system_gd32f30x.c): 开 FPU (CPACR), 配置系统时钟 8 MHz 晶振 -> 120 MHz
 *   2. .data: 初值从 Flash 搬到 RAM
 *   3. .bss : 清零
 *   4. __libc_init_array: C 库初始化 (全局构造函数表是空的)
 *   5. main
 * SystemInit 不依赖 .data, 所以放在搬运之前; 中断在这之前都没开, 不需要先建好栈和向量表。
 * ------------------------------------------------------------------------------- */
    .section  .text.Reset_Handler
    .weak     Reset_Handler
    .type     Reset_Handler, %function

Reset_Handler:
    ldr     r0, =_estack                 /* 栈顶: 从 Flash 启动时内核已经装入 SP, 这里再设一次, 从别的程序跳过来也能用 */
    mov     sp, r0

    ldr     r0, =SystemInit
    blx     r0

/* .data 搬运: for (r3 = 0; r3 < _edata - _sdata; r3 += 4) *(uint32_t *)(_sdata + r3) = *(uint32_t *)(_sidata + r3) */
    ldr     r0, =_sdata
    ldr     r1, =_edata
    ldr     r2, =_sidata
    movs    r3, #0
    b       LoopCopyDataInit

CopyDataInit:
    ldr     r4, [r2, r3]
    str     r4, [r0, r3]
    adds    r3, r3, #4

LoopCopyDataInit:
    adds    r4, r0, r3
    cmp     r4, r1
    bcc     CopyDataInit

/* .bss 清零: for (r2 = _sbss; r2 < _ebss; r2 += 4) *(uint32_t *)r2 = 0   (_sbss、_ebss 都按 4 字节对齐) */
    ldr     r2, =_sbss
    ldr     r4, =_ebss
    movs    r3, #0
    b       LoopFillZerobss

FillZerobss:
    str     r3, [r2]
    adds    r2, r2, #4

LoopFillZerobss:
    cmp     r2, r4
    bcc     FillZerobss

    bl      __libc_init_array
    bl      main

LoopForever:
    b       LoopForever
    .size     Reset_Handler, .-Reset_Handler

/* --------------------------------------------------------------------------------
 * 默认中断服务函数: 没有实现的中断进来后在这里死循环 (调试器停下时看 PC 就知道是哪个中断)
 * ------------------------------------------------------------------------------- */
    .section  .text.Default_Handler,"ax",%progbits
    .type     Default_Handler, %function

Default_Handler:
    b       Default_Handler
    .size     Default_Handler, .-Default_Handler
