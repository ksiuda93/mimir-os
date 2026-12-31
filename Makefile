CXXFLAGS := -std=c++17 -Wall -Wextra -Werror -O2 -Ifirmware/main
.PHONY: test sim
test: build/check build/face.so
	./build/check
	python3 simulator/app.py --check
	python3 -m unittest discover -s gateway

sim: build/face.so
	python3 simulator/app.py

build/check: tests/check.cpp firmware/main/face.hpp firmware/main/gesture.hpp firmware/main/voice.hpp firmware/main/talk_state.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $< -o $@

build/face.so: simulator/bridge.cpp firmware/main/face.hpp firmware/main/gesture.hpp firmware/main/voice.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) -fPIC -shared $< -o $@
