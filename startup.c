/* 最小启动代码: 向量表 + 复位后直接进入 C 库的 __main (初始化变量后调用 main) */
extern void __main(void);
extern unsigned int Image$$ARM_LIB_STACKHEAP$$ZI$$Limit;

static void fault_handler(void)
{
    for (;;) { }
}

__attribute__((section("RESET"), used))
void (* const vectors[16])(void) = {
    (void (*)(void))&Image$$ARM_LIB_STACKHEAP$$ZI$$Limit,
    __main,
    fault_handler,      /* NMI */
    fault_handler,      /* HardFault */
    fault_handler,      /* MemManage */
    fault_handler,      /* BusFault */
    fault_handler,      /* UsageFault */
    0, 0, 0, 0,
    fault_handler,      /* SVC */
    fault_handler,      /* DebugMon */
    0,
    fault_handler,      /* PendSV */
    fault_handler,      /* SysTick */
};
