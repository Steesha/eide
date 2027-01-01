#include "catalog.hpp"

namespace e::catalog {
void addCalculationPlatform(Catalog &c) {
    auto type = [&](const char *name, const char *constructor) {
        c.types << name;
        c.nativeTypes[c.types.size()] = constructor;
        return Id(c.types.size());
    };
    const auto complexType = type("平台复数", "e_complex_new");
    type("平台矩阵运算", "e_science_new");
    type("平台频谱分析", "e_science_new");
    type("平台微积分", "e_science_new");
    type("平台统计分析", "e_science_new");
    type("平台联立方程", "e_science_new");
    type("平台多重回归", "e_science_new");
    type("平台曲线拟合", "e_science_new");
    type("平台特殊函数", "e_science_new");
    const auto big = type("平台大数", "e_big_new");
    type("平台算式解析", "e_science_new");
    constexpr Id real = 0x80000601, arr = 32;

    c.command(1704, "平台复数乘积", "e_complex_mul", complexType,
              {{"复数数据1", complexType}, {"复数数据2", complexType}});
    c.command(1705, "平台复数商", "e_complex_div", complexType,
              {{"复数数据1", complexType}, {"复数数据2", complexType}});
    c.command(1706, "平台复数指数", "e_complex_exp", complexType, {{"复数数据", complexType}});
    c.command(1707, "平台复数模", "e_complex_abs", real, {{"复数数据", complexType}});
    c.command(1708, "平台复数辐角", "e_complex_arg", real, {{"复数数据", complexType}});
    c.command(1709, "平台复数实部", "e_complex_real", real, {{"实例", complexType}});
    c.command(1710, "平台复数虚部", "e_complex_imag", real, {{"实例", complexType}});
    c.command(1711, "平台复数置实部", "e_complex_set_real", boolean,
              {{"实例", complexType}, {"要设置的数据", real}});
    c.command(1712, "平台复数置虚部", "e_complex_set_imag", boolean,
              {{"实例", complexType}, {"要设置的数据", real}});

    c.command(1713, "平台实矩阵乘积", "e_matrix_mul", real,
              {{"实数矩阵1", real, arr}, {"实数矩阵2", real, arr}});
    c.signatures[1713].abi->flags |= 64;
    c.signatures[1713].result += "[]";
    c.command(1717, "平台求实矩阵逆", "e_matrix_inverse", real, {{"实数矩阵", real, arr}});
    c.signatures[1717].abi->flags |= 64;
    c.signatures[1717].result += "[]";
    c.command(1721, "平台矩阵特征分解", "e_matrix_eigen", 0,
              {{"实数矩阵", real, arr},
               {"向量", real, arr},
               {"返回实数矩阵", real, arr},
               {"记数", integer, ref},
               {"收敛标志", boolean, ref}});

    c.command(
        1724, "平台一维傅立叶变换", "e_fft", boolean,
        {{"数据集实值", real, arr}, {"数据集虚值", real, arr}, {"数据点数", integer}, {"逆变换", boolean}});
    c.command(1726, "平台窗口傅立叶变换", "e_fft_window", boolean,
              {{"数据集实值", real, arr},
               {"数据集虚值", real, arr},
               {"数据点数", integer},
               {"抽样数据窗口", integer}});
    c.command(1727, "平台二维傅立叶变换", "e_fft_2d", boolean,
              {{"数据集实值", real, arr}, {"数据集虚值", real, arr}, {"标志", boolean}});
    c.command(1728, "平台能谱周期图", "e_fft_power", boolean,
              {{"数据集实值", real, arr}, {"数据集虚值", real, arr}, {"时间间隔", real}});

    c.command(1729, "平台离散化数值积分", "e_sample_integral", real,
              {{"浮点向量", real, arr}, {"样本区间", real}, {"积分下限", integer}, {"积分上限", integer}});
    c.command(1730, "平台函数数值积分", "e_exp_integral", real,
              {{"样本区间", integer}, {"积分下限", real}, {"积分上限", real}});
    c.command(1731, "平台一阶微分方程", "e_first_order", boolean,
              {{"x已知值", real},
               {"y已知值", real},
               {"要求解的x", real},
               {"允许误差", real},
               {"初始步长", real},
               {"最小步长", real},
               {"y的估值", real, ref},
               {"状态", boolean, ref}});

    c.command(1732, "平台统计数据概要", "e_statistics", boolean,
              {{"原数据", real, arr},
               {"最小值", real, arr},
               {"最大值", real, arr},
               {"范围值", real, arr},
               {"总和", real, arr},
               {"平均值", real, arr},
               {"方差值", real, arr},
               {"标准偏差值", real, arr},
               {"标准误差", real, arr},
               {"众数值", real, arr}});

    c.command(1733, "平台线性方程组", "e_linear_solve", boolean,
              {{"x变量系数", real, arr},
               {"y向量", real, arr},
               {"x变量解", real, arr},
               {"x变量系数逆阵", real, arr},
               {"x矩阵行列式", real, ref}});

    c.command(1735, "平台多重回归", "e_regress", boolean,
              {{"原始数据", real, arr},
               {"x矩阵行列式", real, arr},
               {"回归方程系数", real, arr},
               {"y估值", real, arr},
               {"残差值", real, arr},
               {"标准误差", real, ref},
               {"估计标准误差", real, arr},
               {"r平方值", real, ref},
               {"r值", real, ref},
               {"是否回归矩阵奇异", integer, ref}});

    c.command(1736, "平台二乘曲线拟合", "e_fit_curve", boolean,
              {{"独立变量观察值", real, arr},
               {"相关变量观察值", real, arr},
               {"多项式系数", real, arr},
               {"y估值", real, arr},
               {"残差值", real, arr},
               {"标准误差", real, ref},
               {"估计标准误差", real, arr},
               {"r平方值", real, ref},
               {"r值", real, ref},
               {"是否奇异", integer, ref}});
    c.command(1737, "平台三次多项式方程", "e_spline", boolean,
              {{"x值", real, arr}, {"y值", real, arr}, {"三次样条方程系数", real, arr}});
    c.command(1738, "平台三次样条插值", "e_interpolate", boolean,
              {{"x值", real, arr}, {"三次样条方程系数", real, arr}, {"插值x", real}, {"y值", real, ref}});

    c.command(1739, "平台求双曲正切", "e_tanh", real, {{"x", real}});
    c.command(1740, "平台求双曲余弦", "e_cosh", real, {{"x", real}});
    c.command(1741, "平台求双曲正弦", "e_sinh", real, {{"x", real}});
    c.command(1743, "平台求反双曲正切", "e_atanh", real, {{"x", real}});
    c.command(1744, "平台求伽玛", "e_gamma", real, {{"欲求Gamma的值", real}, {"错误码", integer, ref}});
    c.command(1745, "平台求伽玛对数", "e_log_gamma", real, {{"欲求Gamma的值", real}});
    c.command(1746, "平台求不完全伽玛", "e_gamma_p", real, {{"a", real}, {"x", real}});
    c.command(1747, "平台求不完全伽玛2", "e_gamma_q", real, {{"a", real}, {"x", real}});
    c.command(1748, "平台求贝它", "e_beta", real, {{"x", real}, {"y", real}, {"错误码", integer, ref}});
    c.command(1749, "平台求不完全贝它", "e_beta_i", real, {{"a", real}, {"b", real}, {"x", real}});
    c.command(1750, "平台求贝塞尔", "e_bessel_j", real,
              {{"v", real}, {"x", real}, {"错误码", integer, ref}});
    c.command(1751, "平台求修正贝塞尔", "e_bessel_i", real,
              {{"n", real}, {"y", real}, {"错误码", integer, ref}});
    c.command(1752, "平台求修正贝塞尔R", "e_bessel_r", real,
              {{"n", real}, {"y", real}, {"错误码", integer, ref}});
    c.command(1753, "平台求高斯误差", "e_erf", real, {{"x", real}, {"错误码", integer, ref}});
    c.command(1754, "平台求误差余", "e_erfc", real, {{"x", real}, {"错误码", integer, ref}});
    c.command(1755, "平台求误差实部", "e_erf_real", real,
              {{"x", real}, {"y", real}, {"错误码", integer, ref}});
    c.command(1756, "平台求误差虚部", "e_erf_imag", real, {{"x", real}, {"y", real}});
    c.command(1757, "平台求厄密多项式", "e_hermite", real,
              {{"n", integer}, {"x", real}, {"错误码", integer, ref}});
    c.command(1758, "平台求勒让德方程系数", "e_legendre", real,
              {{"n", integer}, {"x", real}, {"错误码", integer, ref}});
    c.command(1759, "平台求拉格尔", "e_laguerre", real,
              {{"n", integer}, {"a", real}, {"x", real}, {"错误码", integer, ref}});
    c.command(1760, "平台求雅各比方程", "e_jacobi", real,
              {{"n", integer}, {"a", real}, {"b", real}, {"x", real}, {"错误码", integer, ref}});
    c.command(1761, "平台求车切多项式", "e_chebyshev", real,
              {{"n", integer}, {"x", real}, {"错误码", integer, ref}});

    c.command(1764, "平台清空大数", "e_big_clear", boolean, {{"实例", big}});
    c.command(1765, "平台大数导入文本文件", "e_big_load", boolean,
              {{"实例", big}, {"文本文件名", string}, {"忽略非法字符", boolean}});
    c.command(1766, "平台大数导出文本文件", "e_big_save", boolean,
              {{"实例", big}, {"文本文件名", string}, {"覆盖现有", boolean}});
    c.command(1767, "平台大数导入文本", "e_big_read", boolean, {{"实例", big}, {"数字文本", string}});
    c.command(1768, "平台大数导出文本", "e_big_text", string, {{"实例", big}});
    c.command(1769, "平台大数导入数字", "e_calc_number", boolean,
              {{"实例", big}, {"数字", 0x80000000, boxed}});
    c.command(1770, "平台大数取类型", "e_big_type", integer, {{"实例", big}});
    c.command(1771, "平台大数取长度", "e_big_length", integer, {{"实例", big}});
    c.command(1772, "平台大数取整数长度", "e_big_integral_length", integer, {{"实例", big}});
    c.command(1773, "平台大数取小数长度", "e_big_fraction_length", integer, {{"实例", big}});
    c.command(1774, "平台大数取字符", "e_big_char", 0x80000101, {{"实例", big}, {"字符位置序号", integer}});
    c.command(1775, "平台大数导出字节", "e_big_byte", 0x80000101, {{"实例", big}});
    c.command(1776, "平台大数导出短整数", "e_big_short", 0x80000201, {{"实例", big}});
    c.command(1777, "平台大数导出整数", "e_big_int", integer, {{"实例", big}});
    c.command(1778, "平台大数导出长整数", "e_big_long", 0x80000401, {{"实例", big}});
    c.command(1781, "平台大数复制到", "e_big_copy", boolean, {{"实例", big}, {"目标大数", big}});
    c.command(1782, "平台大数取符号", "e_big_positive", boolean, {{"实例", big}});
    c.command(1783, "平台大数是否有小数", "e_big_has_fraction", boolean, {{"实例", big}});
    c.command(1784, "平台大数是否为零", "e_big_is_zero", boolean, {{"实例", big}});
    c.command(1785, "平台比较大数", "e_big_compare", integer, {{"实例", big}, {"比较数据", big}});
    c.command(1790, "平台大数取整数", "e_big_trunc", big, {{"实例", big}});
    c.command(1791, "平台大数取小数", "e_big_fraction", big, {{"实例", big}});
    c.command(1792, "平台大数加减", "e_big_add_sub", big,
              {{"实例", big}, {"计算数据", big}, {"减法", boolean}});
    c.command(1794, "平台大数乘", "e_big_mul", big, {{"实例", big}, {"计算数据", big}});
    c.command(1795, "平台大数除", "e_big_div", big,
              {{"实例", big}, {"计算数据", big}, {"除法精度", integer}});
    c.command(1796, "平台大数整除", "e_big_quotient", big, {{"实例", big}, {"计算数据", big}});
    c.command(1797, "平台大数求余", "e_big_mod", big, {{"实例", big}, {"计算数据", big}});
    c.command(1799, "平台大数取绝对值", "e_big_abs", big, {{"实例", big}});
    c.command(1800, "平台大数负", "e_big_flip", boolean, {{"实例", big}});
    c.command(1801, "平台大数四舍五入", "e_big_round", big, {{"实例", big}, {"舍入位置", integer}});
    c.command(1802, "平台大数清除小数", "e_big_drop_fraction", boolean, {{"实例", big}});
    c.command(1803, "平台大数清除整数", "e_big_drop_integral", boolean, {{"实例", big}});
    c.command(1804, "平台大数清除尾导零", "e_big_trim", boolean, {{"实例", big}});
    c.command(1805, "平台大数求正弦", "e_big_sin", big, {{"实例", big}, {"计算精度", integer}});
    c.command(1806, "平台大数求余弦", "e_big_cos", big, {{"实例", big}, {"计算精度", integer}});
    c.command(1807, "平台大数求正切", "e_big_tan", big, {{"实例", big}, {"计算精度", integer}});
    c.command(1808, "平台大数求余切", "e_big_cot", big, {{"实例", big}, {"计算精度", integer}});

    c.command(1809, "平台求积分表达式", "e_integral_expression", boolean,
              {{"计算表达式", string},
               {"积分上限", real},
               {"积分下限", real},
               {"误差", real},
               {"计算结果", real, ref}});
}
} // namespace e::catalog
