#!/usr/bin/env bash
rm -f ~/.local/lib/aal/libVkLayer_aal.so ~/.local/share/vulkan/implicit_layer.d/VkLayer_aal.json \
      ~/.local/share/aal/aal.py ~/.local/share/applications/aal.desktop ~/.config/autostart/aal-color.desktop
rmdir ~/.local/lib/aal ~/.local/share/aal 2>/dev/null
pkill -f "aal.py --daemon" 2>/dev/null
xrandr --output "$(xrandr | awk '/ connected/{print $1; exit}')" --brightness 1 --gamma 1:1:1
echo "Removed. Settings kept in ~/.config/aal (delete it to wipe them)."
