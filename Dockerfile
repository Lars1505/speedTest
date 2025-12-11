FROM ubuntu:24.04

# Prevent interactive prompts during package installation
ENV DEBIAN_FRONTEND=noninteractive

# Install build dependencies and libraries
RUN apt-get update && apt-get install -y \
    build-essential \
    cmake \
    git \
    libboost-all-dev \
    libssl-dev \
    nlohmann-json3-dev \
    libfmt-dev \
    pkg-config \
    iproute2 \
    net-tools \
    python3 \
    python3-pip \
    python3-pandas \
    python3-matplotlib \
    python3-seaborn \
    && rm -rf /var/lib/apt/lists/*

# Set working directory
WORKDIR /app

# Copy source code
COPY . .

# Build directory
RUN mkdir -p build && cd build && cmake .. && make

# Default command
CMD ["/bin/bash"]
