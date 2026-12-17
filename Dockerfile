FROM ubuntu:26.04 AS sysbase

ENV DEPS="build-essential gdb git cmake libyaml-cpp-dev"
RUN apt-get update && apt-get install -y $DEPS

# install cpptrace
RUN git clone --depth 1 --branch v1.0.4 https://github.com/jeremy-rifkin/cpptrace.git \
    && cmake -S cpptrace -B cpptrace/build \
        -DCMAKE_BUILD_TYPE=Release \
        -DCPPTRACE_USE_EXTERNAL_LIBDWARF=OFF \
        -DCMAKE_INSTALL_PREFIX=/usr/local \
    && cmake --build cpptrace/build -j"$(nproc)" \
    && cmake --install cpptrace/build

COPY . ./src
RUN make -C src clean-all
