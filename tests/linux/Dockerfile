# Test/build environment for display-toggle without a Windows machine.
#   docker build -t display-toggle-test -f tests/linux/Dockerfile .
#   docker run --rm -v "$PWD:/src" -w /src display-toggle-test
# The default command runs the Linux unit tests. MinGW is included so the
# Windows binaries can also be cross-compiled for a compile/link check;
# running them requires Wine or Windows and is not part of the default run.
FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
      g++ g++-mingw-w64-x86-64 make ca-certificates \
 && rm -rf /var/lib/apt/lists/*
CMD ["sh", "tests/linux/run_tests.sh"]
