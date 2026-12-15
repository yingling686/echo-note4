FROM rust:1-bookworm AS builder
RUN apt-get update && apt-get install -y cmake pkg-config libopus-dev
WORKDIR /build
COPY sdk/ .
RUN cargo build --release --locked --bin bridge
FROM python:3.12-slim-bookworm
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates fonts-noto-cjk libopus0 && rm -rf /var/lib/apt/lists/* && pip install --no-cache-dir Pillow
WORKDIR /app
COPY --from=builder /build/target/release/bridge .
COPY auth.py fetch.py app.py schedule.json ./
ENV HOME=/private DATA_DIR=/private/data PYTHONUTF8=1
CMD ["python","-u","app.py"]
