#!/bin/sh
# F072 USB↔SPI 桥的设备发现与稳定命名
#
# 背景：ChirpStack Gateway OS 4.12 上没有 udev / mdev，cdc_acm 的节点名会随
# 重枚举漂移（ttyACM0 -> ttyACM1 ...）。concentratord 打开的是固定路径，一旦
# 漂移就握着失效句柄，收包与统计全部停摆。
#
# v2 起按**序列号**映射，不再"抓到第一台就用"：
#   - 序列号来自芯片 UID（/sys/class/tty/ttyACMx/device/../serial），不可改、天然唯一
#   - 映射表 /etc/sx1302-bridges.conf 一行一台：<名字> <序列号>
#   - 每个条目生成 /dev/ttySX1302-<名字>；第一条同时维护兼容别名 /dev/ttySX1302
#   - 表里没有的桥不生成短名，只在日志里提示序列号，方便补进表里
#
# 这样多块桥可以共存、备件互换不串台、USB 重枚举后名字不漂。

BRIDGE_VID=0483
BRIDGE_PID=5740
BRIDGE_MAP=/etc/sx1302-bridges.conf
BRIDGE_LINK=/dev/ttySX1302
BRIDGE_PREFIX=/dev/ttySX1302-

# 这个 tty 是不是我们的桥
bridge_is_bridge() {
	local dev="$1"
	[ "$(cat "/sys/class/tty/${dev##*/}/device/../idVendor" 2>/dev/null)" = "$BRIDGE_VID" ] || return 1
	[ "$(cat "/sys/class/tty/${dev##*/}/device/../idProduct" 2>/dev/null)" = "$BRIDGE_PID" ] || return 1
	return 0
}

# tty 对应的序列号
bridge_serial() {
	cat "/sys/class/tty/${1##*/}/device/../serial" 2>/dev/null
}

# 按序列号找节点，找不到返回 1
bridge_tty_by_serial() {
	local want="$1"
	local d
	for d in /sys/class/tty/ttyACM*; do
		[ -e "$d" ] || continue
		bridge_is_bridge "$d" || continue
		if [ "$(bridge_serial "$d")" = "$want" ]; then
			echo "/dev/${d##*/}"
			return 0
		fi
	done
	return 1
}

# 第一台（按 sysfs 顺序），用于映射表未命中时的兜底
bridge_first_tty() {
	local d
	for d in /sys/class/tty/ttyACM*; do
		[ -e "$d" ] || continue
		bridge_is_bridge "$d" || continue
		echo "/dev/${d##*/}"
		return 0
	done
	return 1
}

# 打印所有在线桥：<tty> <序列号>
bridge_list() {
	local d
	for d in /sys/class/tty/ttyACM*; do
		[ -e "$d" ] || continue
		bridge_is_bridge "$d" || continue
		echo "/dev/${d##*/} $(bridge_serial "$d")"
	done
}

# 把软链指到（或不指到）某个设备；变化时打日志
bridge_set_link() {
	local link="$1"
	local target="$2"

	if [ -z "$target" ]; then
		if [ -L "$link" ]; then
			rm -f "$link"
			logger -t sx1302-bridge "移除软链 $link（设备不在线）"
		fi
		return 0
	fi

	if [ "$(readlink "$link" 2>/dev/null)" != "$target" ]; then
		ln -sfn "$target" "$link"
		logger -t sx1302-bridge "软链 $link -> $target"
	fi
	return 0
}

# 按映射表刷新所有软链；主设备在线时把它的路径打到 stdout 并返回 0
bridge_link_sync() {
	local primary_dev=""
	local primary_set=0
	local known=""
	local name serial rest dev

	if [ -f "$BRIDGE_MAP" ]; then
		# 注意 `|| [ -n "$name" ]`：文件末尾没有换行时 read 会返回非零，
		# 整行被丢掉（本项目就踩过：唯一一条有效行正好在最后）。
		# tr -d '\r' 防 CRLF——从 Windows 直接编辑过的表会带 \r。
		while read -r name serial rest || [ -n "$name" ]; do
			name=$(echo "$name" | tr -d '\r')
			serial=$(echo "$serial" | tr -d '\r')
			case "$name" in
				""|\#*) continue ;;
			esac
			[ -n "$serial" ] || continue
			known="$known $serial"

			if dev=$(bridge_tty_by_serial "$serial"); then
				bridge_set_link "${BRIDGE_PREFIX}${name}" "$dev"
				if [ "$primary_set" = "0" ]; then
					primary_dev="$dev"
					primary_set=1
				fi
			else
				bridge_set_link "${BRIDGE_PREFIX}${name}" ""
			fi
		done < "$BRIDGE_MAP"
	fi

	# 兜底：表不存在、或主设备没插时按 VID/PID 取第一台，保持旧行为可用，
	# 同时把序列号写进日志，方便直接补进映射表。
	if [ "$primary_set" = "0" ]; then
		if dev=$(bridge_first_tty); then
			serial=$(bridge_serial "$dev")
			case " $known " in
				*" $serial "*)
					logger -t sx1302-bridge "映射表里的 $serial 当前不在线，临时使用 $dev"
					;;
				*)
					logger -t sx1302-bridge "发现未登记的桥 $dev 序列号=$serial，可加入 $BRIDGE_MAP"
					;;
			esac
			primary_dev="$dev"
			primary_set=1
		fi
	fi

	if [ "$primary_set" = "0" ]; then
		bridge_set_link "$BRIDGE_LINK" ""
		return 1
	fi

	bridge_set_link "$BRIDGE_LINK" "$primary_dev"
	echo "$primary_dev"
	return 0
}