#!/usr/bin/env bash
set -e
cd "$(dirname "$0")"
sudo pacman -S --needed --noconfirm vulkan-headers gcc python-gobject gtk3 xorg-xrandr
if ! command -v vibrant-cli >/dev/null; then
  echo "Building vibrant-cli (saturation support)..."
  ( sudo pacman -S --needed --noconfirm cmake git libxnvctrl libxrandr &&
    tmp=$(mktemp -d) && git clone --depth 1 https://github.com/libvibrant/libvibrant "$tmp/lv" &&
    cmake -S "$tmp/lv" -B "$tmp/lv/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local -DCMAKE_POLICY_VERSION_MINIMUM=3.5 &&
    cmake --build "$tmp/lv/build" -j && sudo cmake --install "$tmp/lv/build" && sudo ldconfig
  ) || echo "!! vibrant-cli build failed; saturation will be disabled. Try: paru -S vibrant-cli"
fi
mkdir -p ~/.local/lib/aal ~/.local/share/aal ~/.local/share/vulkan/implicit_layer.d ~/.config/autostart ~/.local/share/applications
gcc -shared -fPIC -O2 -o ~/.local/lib/aal/libVkLayer_aal.so aal_layer.c -lpthread
cat > ~/.local/share/vulkan/implicit_layer.d/VkLayer_aal.json <<J
{"file_format_version":"1.1.2","layer":{"name":"VK_LAYER_AAL_antilag1","type":"GLOBAL","library_path":"$HOME/.local/lib/aal/libVkLayer_aal.so","api_version":"1.4.0","implementation_version":"1","description":"Anti-Lag 1 style CPU frame pacing","functions":{"vkNegotiateLoaderLayerInterfaceVersion":"vkNegotiateLoaderLayerInterfaceVersion"},"disable_environment":{"DISABLE_AAL":"1"}}}
J
install -m755 aal.py ~/.local/share/aal/aal.py
printf '[Desktop Entry]\nType=Application\nName=AAL Anti-Lag & Color\nExec=python3 %s/.local/share/aal/aal.py\nIcon=video-display\nCategories=Settings;\n' "$HOME" > ~/.local/share/applications/aal.desktop
printf '[Desktop Entry]\nType=Application\nName=AAL Color\nExec=python3 %s/.local/share/aal/aal.py --daemon\n' "$HOME" > ~/.config/autostart/aal-color.desktop
echo "Done. Open 'AAL Anti-Lag & Color' from your menu, then log out/in once for the color daemon."
