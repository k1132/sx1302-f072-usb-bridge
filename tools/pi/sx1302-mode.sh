#!/bin/sh
# 网关接入模式切换：40pin SPI / USB 桥
#
# 用法：
#   sx1302-mode status          查看当前模式、设备、服务、心跳
#   sx1302-mode spi  --yes      切到 40pin SPI（需先把排线接回 Pi）
#   sx1302-mode usb  --yes      切到 USB 桥（需 F072 已插好）
#
# 改动的三项（三者互相独立，缺一不可）：
#   usb               1 = USB 桥，0 = SPI
#   com_dev_path      /dev/ttySX1302（USB） 或 /dev/spidev0.0（SPI）
#   sx1302_reset_chip / _pin   SPI 需要 /dev/gpiochip0 + 23；USB 模式下必须清空
#
# 参考：docs/树莓派M302L-470P网关配置.md 第 12 节

BACKUP=/root/gw-backup/concentratord-spi.uci
SERVICE=/etc/init.d/chirpstack-concentratord
CFG=/etc/config/chirpstack-concentratord
LINK=/dev/ttySX1302
SPIDEV=/dev/spidev0.0

usage() {
	echo "用法："
	echo "  $0 status          查看当前状态"
	echo "  $0 spi --yes       切到 40pin SPI"
	echo "  $0 usb --yes       切到 USB 桥"
}

need_confirm() {
	for a in "$@"; do
		if [ "$a" = "--yes" ]; then
			return 0
		fi
	done
	echo "$1"
	return 1
}

show_status() {
	echo "=== 接入方式 ==="
	usb=$(uci get chirpstack-concentratord.@sx1302[0].usb 2>/dev/null)
	if [ "$usb" = "1" ]; then
		echo "USB 桥模式"
	else
		echo "SPI 模式"
	fi
	echo
	echo "=== UCI 相关项 ==="
	uci show chirpstack-concentratord | grep -E "@sx1302\[0\]\.(usb|com_dev_path|sx1302_reset)"
	echo
	echo "=== 设备节点 ==="
	ls -l $SPIDEV 2>/dev/null || echo "$SPIDEV 不存在（SPI 未启用或内核未加载）"
	ls -l $LINK 2>/dev/null || echo "$LINK 不存在（USB 桥未插或未初始化）"
	echo
	echo "=== 桥设备（按序列号命名） ==="
	. /usr/bin/sx1302-bridge-lib.sh
	if bridges=$(bridge_list) && [ -n "$bridges" ]; then
		echo "$bridges" | while read -r tty sn; do
			echo "$tty  序列号 $sn"
		done
	else
		echo "未发现桥设备"
	fi
	echo "--- 映射表 $BRIDGE_MAP ---"
	if [ -f "$BRIDGE_MAP" ]; then
		grep -v '^[[:space:]]*#' "$BRIDGE_MAP" | sed '/^[[:space:]]*$/d'
	else
		echo "不存在（走 VID/PID 兜底，多台会串台）"
	fi
	echo "--- 当前软链 ---"
	for l in /dev/ttySX1302 /dev/ttySX1302-*; do
		[ -L "$l" ] && echo "$l -> $(readlink "$l")"
	done
	echo
	echo "=== 服务 ==="
	for s in sx1302-bridge sx1302-bridge-watchdog chirpstack-concentratord; do
		if [ -x /etc/init.d/$s ]; then
			printf "%-28s" "$s"
			if /etc/init.d/$s status >/dev/null 2>&1; then
				echo "running"
			else
				echo "stopped"
			fi
		fi
	done
	echo
	echo "=== 心跳（唯一可信的存活判据）==="
	logread | grep "Publishing stats event" | tail -2
	logread | grep -i "gateway_id" | tail -1
}

to_spi() {
	need_confirm "将切到 SPI 模式，USB 桥失效。确认 40pin 排线已接回 Pi 后加 --yes 执行。" "$@" || exit 1
	if [ ! -f $BACKUP ]; then
		echo "找不到备份 $BACKUP，中止"
		exit 1
	fi
	if [ ! -c $SPIDEV ]; then
		echo "警告：$SPIDEV 不存在，SPI 可能没启用，仍继续"
	fi

	echo "[1/5] 停止 concentratord"
	$SERVICE stop >/dev/null 2>&1
	sleep 1

	echo "[2/5] 还原 SPI 配置"
	cp $BACKUP $CFG
	uci commit chirpstack-concentratord
	uci show chirpstack-concentratord | grep -E "@sx1302\[0\]\.(usb|com_dev_path|sx1302_reset)"

	echo "[3/5] 停用 USB 桥服务"
	/etc/init.d/sx1302-bridge-watchdog stop >/dev/null 2>&1
	/etc/init.d/sx1302-bridge-watchdog disable >/dev/null 2>&1
	/etc/init.d/sx1302-bridge stop >/dev/null 2>&1
	/etc/init.d/sx1302-bridge disable >/dev/null 2>&1
	rm -f $LINK

	echo "[4/5] 启动 concentratord"
	$SERVICE start >/dev/null 2>&1
	sleep 6

	echo "[5/5] 检查"
	show_status
}

to_usb() {
	need_confirm "将切到 USB 桥模式。确认 F072 已连好、橙板 5V 已接后加 --yes 执行。" "$@" || exit 1

	echo "[1/5] 停止 concentratord"
	$SERVICE stop >/dev/null 2>&1
	sleep 1

	echo "[2/5] 写入 USB 配置"
	uci set chirpstack-concentratord.@sx1302[0].usb=1
	uci set chirpstack-concentratord.@sx1302[0].com_dev_path=$LINK
	uci -q delete chirpstack-concentratord.@sx1302[0].sx1302_reset_chip
	uci -q delete chirpstack-concentratord.@sx1302[0].sx1302_reset_pin
	uci commit chirpstack-concentratord
	uci show chirpstack-concentratord | grep -E "@sx1302\[0\]\.(usb|com_dev_path|sx1302_reset)"

	echo "[3/5] 启用桥服务并生成软链"
	/etc/init.d/sx1302-bridge enable >/dev/null 2>&1
	/etc/init.d/sx1302-bridge start >/dev/null 2>&1
	/etc/init.d/sx1302-bridge-watchdog enable >/dev/null 2>&1
	/etc/init.d/sx1302-bridge-watchdog start >/dev/null 2>&1

	i=0
	while [ ! -e $LINK ] && [ $i -lt 10 ]; do
		sleep 1
		i=$((i + 1))
	done
	if [ ! -e $LINK ]; then
		echo "警告：$LINK 未生成，检查 F072 是否插好"
	fi

	echo "[4/5] 启动 concentratord"
	$SERVICE start >/dev/null 2>&1
	sleep 6

	echo "[5/5] 检查"
	show_status
}

case "$1" in
	status)
		show_status
		;;
	spi)
		shift
		to_spi "$@"
		;;
	usb)
		shift
		to_usb "$@"
		;;
	*)
		usage
		exit 1
		;;
esac