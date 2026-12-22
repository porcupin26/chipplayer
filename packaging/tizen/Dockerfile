# The compiler for the TV app. Its output still runs in the browser engine of 2020 TVs, Chromium 69.
FROM emscripten/emsdk:3.1.56
RUN apt-get update && apt-get install -y --no-install-recommends ninja-build && rm -rf /var/lib/apt/lists/*
RUN npm install -g esbuild@0.21.5
