`run_sil.py`使用宿主C编译器执行同一份生产控制核心，结果在`../build/host/`。通过仓库根目录的`python firmware/tools/build.py --test`一并构建并运行。状态迁移、保护边界和随机不变量测试不等同于STM32外设、SPICE模拟功率级或实板验证；人工G_F尚未签署。
