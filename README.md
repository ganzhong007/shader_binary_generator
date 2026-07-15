# ATK (aarch64 + Mali-400) Wayland/Weston GLES2 Triangle + Program Binary

在 Weston 上绘制彩色三角形，并用 `GL_OES_get_program_binary` 导出 program binary。

## 编译

```bash
source /opt/petalinux/2020.2/environment-setup-aarch64-xilinx-linux
make
```

链接：`libwayland-client`、`libwayland-egl`、Wayland 版 `libMali`（GLES/EGL）。

## 板上运行（Weston 需已启动）

```bash
export XDG_RUNTIME_DIR=/run/user/0
export WAYLAND_DISPLAY=wayland-0
./triangle --frames 60
```

生成：

- `triangle_program.bin`
- `triangle_program.format`（`binaryFormat`，加载时必需）

加载 binary：

```bash
./triangle --load --frames 60
```

## 从 PC 推送并取回

```bash
export BOARD=root@192.168.137.249
./fetch_binary.sh
```
