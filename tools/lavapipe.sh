#!/usr/bin/env bash
# Runs tests as the nightly run's Vulkan job does, on lavapipe (Mesa's Vulkan on
# the CPU) under the validation layer, in Docker: for a machine that has none, or
# whose own driver draws other than the pictures that are kept.
#
#     tools/lavapipe.sh -p terrain-renderer --filter 'tag:nightly'
#     tools/lavapipe.sh --update -p terrain-renderer GoldenImageTests
#
# What follows is given to 'sable test'. With --update, the golden images that
# differ or aren't there are written, and copied back into packages/. What failing
# tests attach is copied to target/test-attachments.
#
# The first run makes an image with the toolchain that sable-toolchain names, for
# which it needs the GitHub CLI; the packages it builds stay in a volume. Always
# x64, as in CI: on ARM, lavapipe crashes while it traces rays. Where a Mac
# emulates that it is without AVX, with which Rosetta gets some shaders wrong: their
# pictures would be too. Rays crash without it there, so ray-tracing alone is run
# with LAVAPIPE_AVX=1.
set -euo pipefail
cd "$(dirname "$0")/.."

update=0
if [[ "${1:-}" == --update ]]; then
    update=1
    shift
fi

version=$(tr -d '[:space:]' < sable-toolchain)
image=engine-lavapipe:$version
if ! docker image inspect "$image" > /dev/null 2>&1; then
    context=$(mktemp -d)
    gh release download "v$version" -R Rikarin/Sable -p "sable-$version-linux-x64.tar.gz" -D "$context"
    cat > "$context/Dockerfile" <<DOCKERFILE
FROM ubuntu:26.04
RUN apt-get update -qq && apt-get install -y -qq clang lld git ca-certificates python3 libvulkan1 libvulkan-dev mesa-vulkan-drivers vulkan-validationlayers vulkan-tools > /dev/null
ADD sable-$version-linux-x64.tar.gz /opt/
RUN ln -s /opt/sable-$version-linux-x64 /opt/sable
ENV PATH=/opt/sable:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
ENV PLATFORM_REQUIRE_VULKAN=1 VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json
WORKDIR /engine
DOCKERFILE
    docker build --platform linux/amd64 -t "$image" "$context"
    rm -r "$context"
fi

settings=(-e "SABLE_UPDATE_SNAPSHOTS=$update")
if [[ "$(uname -m)" == arm64 && -z "${LAVAPIPE_AVX:-}" ]]; then
    settings+=(-e LP_NATIVE_VECTOR_WIDTH=128 -e GALLIUM_OVERRIDE_CPU_CAPS=sse4.1)
fi

volumes=(-v engine-lavapipe:/engine -v engine-lavapipe-home:/root/.sable)
# What was deleted here is to be gone there.
docker run --rm --platform linux/amd64 "${volumes[@]}" "$image" rm -rf packages target/test-attachments target/pictures
container=$(docker create --platform linux/amd64 "${settings[@]}" "${volumes[@]}" "$image" bash -c '
    status=0
    sable test "$@" || status=$?
    mkdir -p target/pictures
    find packages -path "*/pictures/*.png" -exec cp --parents {} target/pictures \;
    exit $status' bash "$@")
trap 'docker rm -f "$container" > /dev/null' EXIT

# The packages of other repositories, so that no login is needed in there.
if [[ -d "$HOME/.sable/sources" ]]; then
    COPYFILE_DISABLE=1 tar cf - --no-xattrs -C "$HOME/.sable" sources | docker cp - "$container:/root/.sable"
fi

# The files as they are here, those that git knows or would.
git ls-files -co --exclude-standard | while read -r file; do [[ ! -f "$file" ]] || echo "$file"; done \
    | COPYFILE_DISABLE=1 tar cf - --no-xattrs -T - | docker cp - "$container:/engine"

status=0
docker start -a "$container" || status=$?
if [[ $update == 1 ]]; then
    docker cp "$container:/engine/target/pictures/packages" .
fi

if [[ $status != 0 ]]; then
    mkdir -p target
    docker cp "$container:/engine/target/test-attachments" target/ 2> /dev/null || true
fi

exit $status
