PB3 电源按键示例
================

功能
----

本示例按照 AI-Toy-Movement V21 原理图实现：PB4 是低电平有效的按键输入，
PB3 是电源锁存输出。

* 按键通过 D8 直接拉低 Q1 栅极，上电后 PB4 可以检测到低电平；
* CP 进入 main 后先读取 PB3 的 AON force 状态；若 PB3 已锁存为高（例如 OTA
  软复位），立即恢复 force high 并保持供电；
* 若 PB3 未锁存为高（首次按键启动或关机残压重启），保持 force low 并等待
  PB4 长按；
* PB4 连续按下 3 秒后，对 PB3 执行 AON IOMUX force high，Q4 导通并保持上电；
* 松开按键后再次连续按下 3 秒，对 PB3 执行 AON IOMUX force low；
* PB3 拉低后，按键仍通过 D8 保持供电，松开按键才会真正断电；
* 轮询周期为 10 ms，同时启用 GPIO 硬件消抖；
* 只有检测到连续 100 ms 松开才会清除长按计时，短毛刺不会导致长按失效。
* 启动日志会打印复位原因和复位前保留的 PB3 锁存状态。

构建
----

.. code-block:: shell

   ./build.sh -S apps/pb3-power-key -DBOARD=arcs_evb -B build/pb3-power-key

硬件说明
--------

GPIOB_04 对应原理图网络 ``POWER_KEY``，GPIOB_03 对应 ``PWR_LOCK``。PB3 不是
按键采样引脚，force high 后应持续保持；按键状态始终从 PB4 读取。
