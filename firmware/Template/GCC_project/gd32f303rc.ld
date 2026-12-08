/*
 * gd32f303rc.ld -- GD32F303RC 的链接脚本 (arm-none-eabi-gcc)
 *
 * 存储器划分, 与 Keil 工程 (Keil5_project/Project.sct) 一致: 单一镜像, 不分区。
 *
 *   Flash  0x08000000, 256 KB : 中断向量表、代码、常量, 以及 .data 的初值 (加载地址)
 *   SRAM   0x20000000, 48 KB  : .data、.bss 从 0x20000000 起向上排, 栈从 RAM 末端向下生长
 *
 * 启动代码 (startup_gd32f30x_hd.S) 用到的链接符号:
 *   _estack  栈顶 (= 向量表第 1 项, 复位时内核自动装入 SP)
 *   _sidata  .data 初值在 Flash 里的起始地址      _sdata / _edata  .data 在 RAM 里的起止地址
 *   _sbss / _ebss                               .bss 的起止地址 (清零用)
 */

ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 256K
    RAM   (rw) : ORIGIN = 0x20000000, LENGTH = 48K
}

/* 栈顶 = RAM 起始地址 + RAM 容量 = 0x20000000 + 0xC000 = 0x2000C000 */
_estack = ORIGIN(RAM) + LENGTH(RAM);

/* 链接时预留的堆和栈 (只是检查 RAM 够不够, 运行时不占用变量空间):
 *   栈 2 KB   -- Keil 工程是 1 KB; GCC + newlib 的调用层次相近, 留一倍余量
 *   堆 0.5 KB -- 固件不用 malloc, 留给库函数以防万一 */
_Min_Heap_Size  = 0x200;    /* 0.5 KB */
_Min_Stack_Size = 0x800;    /* 2 KB */

SECTIONS
{
    /* 中断向量表: 必须在 Flash 最开头 (上电后内核从 0x08000000 取栈顶, 从 0x08000004 取复位向量) */
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } >FLASH

    /* 代码 */
    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.glue_7)
        *(.glue_7t)
        *(.eh_init)

        KEEP (*(.init))
        KEEP (*(.fini))

        . = ALIGN(4);
        _etext = .;        /* 代码结束地址 */
    } >FLASH

    /* 只读常量 */
    .rodata :
    {
        . = ALIGN(4);
        *(.rodata)
        *(.rodata*)
        . = ALIGN(4);
    } >FLASH

    /* ARM EHABI 的栈展开表 (C 代码用不到, 库函数引用了它的起止符号, 所以保留节定义) */
    .ARM.extab :
    {
        *(.ARM.extab* .gnu.linkonce.armextab.*)
    } >FLASH

    .ARM :
    {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } >FLASH

    /* C++ 全局构造函数表。C 工程里是空的, 但 __libc_init_array 引用这些起止符号 */
    .preinit_array :
    {
        PROVIDE_HIDDEN (__preinit_array_start = .);
        KEEP (*(.preinit_array*))
        PROVIDE_HIDDEN (__preinit_array_end = .);
    } >FLASH

    .init_array :
    {
        PROVIDE_HIDDEN (__init_array_start = .);
        KEEP (*(SORT(.init_array.*)))
        KEEP (*(.init_array*))
        PROVIDE_HIDDEN (__init_array_end = .);
    } >FLASH

    .fini_array :
    {
        PROVIDE_HIDDEN (__fini_array_start = .);
        KEEP (*(SORT(.fini_array.*)))
        KEEP (*(.fini_array*))
        PROVIDE_HIDDEN (__fini_array_end = .);
    } >FLASH

    /* 有初值的全局变量: 运行地址在 RAM, 初值 (加载地址) 紧接在 Flash 的常量后面。
     * 启动代码按 _sidata -> _sdata .. _edata 拷贝 */
    _sidata = LOADADDR(.data);

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } >RAM AT> FLASH

    /* 没有初值 (或初值为 0) 的全局变量: 不占 Flash, 启动代码按 _sbss .. _ebss 清零 */
    . = ALIGN(4);
    .bss :
    {
        _sbss = .;
        __bss_start__ = _sbss;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
        __bss_end__ = _ebss;
    } >RAM

    /* 预留堆和栈: 放在 .bss 后面, 让 "已用 RAM + 堆 + 栈" 超过 48 KB 时链接报错, 而不是运行时栈撞上变量。
     * end / _end 是 newlib 的 _sbrk() 取堆起始地址用的符号 */
    ._user_heap_stack :
    {
        . = ALIGN(8);
        PROVIDE ( end = . );
        PROVIDE ( _end = . );
        . = . + _Min_Heap_Size;
        . = . + _Min_Stack_Size;
        . = ALIGN(8);
    } >RAM

    /* 编译器的目标属性记录 (CPU / FPU / 浮点 ABI), 不进镜像 */
    .ARM.attributes 0 : { *(.ARM.attributes) }
}
