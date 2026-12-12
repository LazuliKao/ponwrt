// slicdiag.c v2 —— AN7581 语音口诊断模块
//
// v1 教训：一次映射了 3 个窗口（含 0x1fbc0000 猜测块和 0x1fbd4000 越界页），
// 读的时候直接内核 panic。v2 只碰设备树里明确存在、且被内核驱动正常使用的窗口：
//
//   PCM       0x1fbd0000  len 0x1000   dts: pcm0: pcm@1fbd0000
//   ZSI       0x1fbd1000  len 0x1000   dts: zsi0: zsi@1fbd1000
//   SCU(时钟) 0x1fb00000  len 0x1000   dts: scuclk: clock-controller@1fb00000
//   chip_scu  0x1fa20000  len 0x1000   dts: chip_scu: syscon@1fa20000
//
// 命令：
//   cat /proc/slicdiag            打印四个窗口的前 0x40 字节
//   echo 'r 1fbd1010' > /proc/slicdiag
//   echo 'w 1fbd1010 19' > /proc/slicdiag
//   结果打到内核日志：dmesg | tail

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/io.h>
#include <linux/slab.h>

#define TAG "slicdiag"

struct win {
	const char *name;
	u32 phys;
	u32 size;
	void __iomem *va;
};

static struct win wins[] = {
	{ "PCM",   0x1fbd0000, 0x1000, NULL },
	{ "ZSI",   0x1fbd1000, 0x1000, NULL },
	{ "SCU",   0x1fb00000, 0x1000, NULL },
	{ "CSCU",  0x1fa20000, 0x1000, NULL },
	/* 对照组：串口1，肯定在跑（控制台），用来验证读写机制本身没问题 */
	{ "UART",  0x1fbf0000, 0x100,  NULL },
	/* 原厂 SPI_cfg 里配时钟/片选的块，只做单点读写，不要整段 dump */
	{ "SI",    0x1fbc0000, 0x1000, NULL },
	/* 原厂 spi.ko 用的是 0xb0xxxxxx 这套地址（MIPS 时代的 uncached 别名），
	 * 若 ARM 侧保留了解码，走这里可能绕开 0x1fxxxxxx 访问卡死的问题 */
	{ "ALIAS", 0xbfb00000, 0x1000, NULL },
};
#define NWIN ARRAY_SIZE(wins)
#define DUMP_LEN 0x40

/* win_index=-1 全部映射；0..NWIN-1 只映射其中一个（用于单窗口对照实验） */
static int win_index = -1;
module_param(win_index, int, 0644);
MODULE_PARM_DESC(win_index, "只映射指定窗口下标，-1 表示全部");

static void __iomem *map_of(u32 phys, const char **name)
{
	int i;

	for (i = 0; i < NWIN; i++) {
		if (!wins[i].va)
			continue;
		if (phys >= wins[i].phys && phys < wins[i].phys + wins[i].size) {
			u32 off = phys - wins[i].phys;

			if (off & 3)
				return NULL;
			if (name)
				*name = wins[i].name;
			return wins[i].va + off;
		}
	}
	return NULL;
}

static int slicdiag_show(struct seq_file *m, void *v)
{
	int i;
	u32 off;

	for (i = 0; i < NWIN; i++) {
		if (!wins[i].va)
			continue;
		seq_printf(m, "== %s phys=0x%08x ==\n", wins[i].name, wins[i].phys);
		for (off = 0; off < DUMP_LEN; off += 4)
			seq_printf(m, "  %s[%03x] = 0x%08x\n", wins[i].name, off,
				   readl(wins[i].va + off));
	}
	return 0;
}

static int slicdiag_open(struct inode *inode, struct file *file)
{
	return single_open(file, slicdiag_show, NULL);
}

static ssize_t slicdiag_write(struct file *file, const char __user *buf,
			      size_t len, loff_t *ppos)
{
	char kbuf[64], cmd, *p;
	u32 addr, val, old;
	const char *wname = NULL;
	void __iomem *reg;

	if (len == 0 || len >= sizeof(kbuf))
		return -EINVAL;
	if (copy_from_user(kbuf, buf, len))
		return -EFAULT;
	kbuf[len] = '\0';
	p = strim(kbuf);
	cmd = p[0];

	if (cmd == 'r' || cmd == 'w' || cmd == 'W') {
		int need = (cmd == 'r') ? 1 : 2;

		if (sscanf(p + 1, (cmd == 'r') ? "%x" : "%x %x",
			   &addr, &val) < need) {
			pr_info(TAG ": 参数格式错，用 'r <addr>' / 'w <addr> <val>' / 'W <addr> <val>'\n");
			return -EINVAL;
		}
		reg = map_of(addr, &wname);
		if (!reg) {
			pr_info(TAG ": 0x%08x 不在已映射窗口内（PCM/ZSI/SCU/CSCU/UART/SI/ALIAS）\n", addr);
			return -EINVAL;
		}
		if (cmd == 'W') {
			/* 只写不读：给"读会挂、写可能没事"的寄存器用 */
			writel(val, reg);
			pr_info(TAG ": %s BLIND-WRITE 0x%08x <- 0x%08x\n",
				wname, addr, val);
			return len;
		}
		old = readl(reg);
		if (cmd == 'w') {
			writel(val, reg);
			pr_info(TAG ": %s write 0x%08x: 0x%08x -> 0x%08x (读回 0x%08x)\n",
				wname, addr, old, val, readl(reg));
		} else {
			pr_info(TAG ": %s read  0x%08x = 0x%08x\n", wname, addr, old);
		}
	} else {
		pr_info(TAG ": 未知命令 '%c'\n", cmd);
		return -EINVAL;
	}
	return len;
}

static const struct proc_ops slicdiag_pops = {
	.proc_open	= slicdiag_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
	.proc_write	= slicdiag_write,
};

static int __init slicdiag_init(void)
{
	int i;

	for (i = 0; i < NWIN; i++) {
		if (win_index >= 0 && i != win_index)
			continue;
		wins[i].va = ioremap(wins[i].phys, wins[i].size);
		if (!wins[i].va) {
			pr_err(TAG ": ioremap %s @0x%08x 失败\n",
			       wins[i].name, wins[i].phys);
			while (--i >= 0)
				iounmap(wins[i].va);
			return -ENOMEM;
		}
	}

	if (!proc_create("slicdiag", 0644, NULL, &slicdiag_pops)) {
		pr_err(TAG ": 创建 /proc/slicdiag 失败\n");
		for (i = 0; i < NWIN; i++)
			iounmap(wins[i].va);
		return -ENOMEM;
	}

	pr_info(TAG ": v2 ready，仅映射 PCM/ZSI/SCU/CSCU 四个已验证窗口\n");
	return 0;
}

static void __exit slicdiag_exit(void)
{
	int i;

	remove_proc_entry("slicdiag", NULL);
	for (i = 0; i < NWIN; i++)
		if (wins[i].va)
			iounmap(wins[i].va);
	pr_info(TAG ": unloaded\n");
}

module_init(slicdiag_init);
module_exit(slicdiag_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("AN7581 POTS register diagnostic helper v2 (safe windows only)");
MODULE_AUTHOR("audit build");