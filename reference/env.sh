# Set SDK to the /usr subtree of a private Mesa installation if required.
if [ -n "${SDK:-}" ]; then
  export VK_ICD_FILENAMES="$SDK/share/vulkan/icd.d/lvp_icd.json"
  export LD_LIBRARY_PATH="$SDK/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
export XDG_RUNTIME_DIR="$PWD/deps/xdg"
mkdir -p -m 700 "$XDG_RUNTIME_DIR"
export MESA_SHADER_CACHE_DISABLE=true
