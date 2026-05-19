#!/bin/bash
# setup.sh — Download Boost 1.53 headers and build CloudMdsQL
# Usage: bash setup.sh

set -e

BOOST_VERSION="1.53.0"
BOOST_DIR="boost_1_53_0"
BOOST_TAR="${BOOST_DIR}.tar.gz"
BOOST_URL="https://archives.boost.io/release/${BOOST_VERSION}/source/${BOOST_TAR}"
SRC_DIR="$(dirname "$0")/src"

# ── Check dependencies ────────────────────────────────────────────
command -v g++ >/dev/null 2>&1 || { echo "Error: g++ not found. Install g++ 4.7 or later."; exit 1; }
command -v make >/dev/null 2>&1 || { echo "Error: make not found."; exit 1; }
command -v curl >/dev/null 2>&1 || command -v wget >/dev/null 2>&1 || {
  echo "Error: neither curl nor wget found. Install one of them."; exit 1;
}

# ── Download Boost ────────────────────────────────────────────────
if [ -d "${SRC_DIR}/boost" ]; then
  echo "Boost headers already present at src/boost/ — skipping download."
else
  echo "Downloading Boost ${BOOST_VERSION} (headers only, ~80 MB)..."
  if command -v curl >/dev/null 2>&1; then
    curl -L --progress-bar -o "/tmp/${BOOST_TAR}" "${BOOST_URL}"
  else
    wget -q --show-progress -O "/tmp/${BOOST_TAR}" "${BOOST_URL}"
  fi

  echo "Extracting Boost headers..."
  tar -xzf "/tmp/${BOOST_TAR}" -C /tmp

  echo "Installing headers to src/boost/..."
  mv "/tmp/${BOOST_DIR}/boost" "${SRC_DIR}/boost"

  # Clean up
  rm -f "/tmp/${BOOST_TAR}"
  rm -rf "/tmp/${BOOST_DIR}"

  echo "Boost headers installed."
fi

# ── Build ─────────────────────────────────────────────────────────
echo "Building CloudMdsQL..."
cd "${SRC_DIR}"
make

echo ""
echo "Build successful. Binaries in src/:"
echo "  mdbql       — standalone compiler executable"
echo "  libmdbql.a  — static library"
echo "  libmdbql.so — dynamic library"
echo ""
echo "Quick test:"
echo "  ./mdbql queries/07_Oper_JOIN.mdbql"
