v1.0.1  代号「衡」  维护版，计算结果与 v1.0.0 一致

ADDED
- 测试脚本版本取值加兜底，取不到时正常报 FAIL，不再因 set -u 整个脚本退出
- 版本断言改为匹配 1.0.x，以后升补丁号不用再改

FIXED
- Makefile 编译规则 <-o 补空格为 < -o
- 默认编译 warning 从 3 个降到 0

DELETED
- limit.c: tends_to_zero 内的 consts 计数器，只写不读
- limit.c: tends_to_zero()，无任何调用，逻辑已并入 limit_at_infinity
- limit.c: tends_to_inf()，无任何调用，逻辑已并入 limit_one_pow_inf
  （v1.0.0 记为“已定义未接入”，防 1^∞ 死循环注释保留在 limit_one_pow_inf 内）

许可 GNU AGPL-3.0-only，不带“或更新版本”
编译 make clean && make CC=clang && ./tp.sh
校验 ./ara --version → Ara-MathSky 1.0.1 衡
