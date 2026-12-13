# Alternative build for hosts with GNU Make and no CMake.
CXXFLAGS ?= -O2
CFLAGS ?= -O2
CPPFLAGS += -Isrc -Inative -Inative/voice -Iinclude
CXXFLAGS += -std=c++17 -MMD -MP
CFLAGS += -MMD -MP
CORE := src/raw_frontend.cpp src/spectrum.cpp src/modulation.cpp src/symbol_history.cpp src/cohort.cpp src/slot_state.cpp src/frontend.cpp src/fm_measurement.cpp src/fm_scope.cpp src/fm_spectrum.cpp src/fm_sweep.cpp src/fm_residual.cpp src/fm_residual_io.cpp src/fm_transfer.cpp src/fm_transfer_io.cpp src/m17_receiver.cpp native/analyzer.cpp native/voice/decoder.cpp native/voice/audio_decoder.cpp
OBJS := $(addprefix build-make/,$(CORE:.cpp=.o))
all: build-make/dmr_replay
build-make/%.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@
build-make/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
build-make/libdmr_core.a: $(OBJS) Makefile
	$(RM) $@
	$(AR) rcs $@ $(OBJS)
build-make/dmr_replay: build-make/src/main.o build-make/src/rtl_input.o build-make/libdmr_core.a
	$(CXX) $(LDFLAGS) $^ -pthread -ldl -o $@
build-make/dmr_extract_decisions: build-make/tools/dmr_extract_decisions.o build-make/libdmr_core.a
	$(CXX) $(LDFLAGS) $^ -pthread -ldl -o $@
-include build-make/tools/dmr_extract_decisions.d
build-make/test_%: build-make/tests/test_%.o build-make/libdmr_core.a
	$(CXX) $(LDFLAGS) $^ -ldl -o $@
test: build-make/test_raw build-make/test_spectrum build-make/test_modulation build-make/test_symbol_history build-make/test_cohort build-make/test_slots all build-make/test_core build-make/test_frontend build-make/test_fm_measurement build-make/test_fm_scope build-make/test_fm_spectrum build-make/test_fm_sweep build-make/test_fm_residual build-make/test_fm_transfer
	./build-make/test_raw
	./build-make/test_spectrum
	./build-make/test_modulation
	./build-make/test_symbol_history
	./build-make/test_cohort
	./build-make/test_slots
	./build-make/test_core
	./build-make/test_frontend
	./build-make/test_fm_measurement
	./build-make/test_fm_scope
	./build-make/test_fm_spectrum
	./build-make/test_fm_sweep
	./build-make/test_fm_residual
	./build-make/test_fm_transfer
ifdef DMR_REFERENCE_DIR
	python3 tests/test_fm_replay.py build-make/dmr_replay
	python3 tests/test_fm_spectrum_replay.py build-make/dmr_replay
	python3 tests/test_fm_residual_replay.py build-make/dmr_replay
	python3 tests/test_fm_transfer_replay.py build-make/dmr_replay
	python3 tests/test_level_replay.py build-make/dmr_replay --dmr-only
	python3 tests/test_symbol_history_replay.py build-make/dmr_replay --dmr-only
ifeq ($(DMR_REFERENCE_AUDIO),1)
	$(MAKE) build-make/test_session
	./build-make/test_session "$(DMR_REFERENCE_DIR)/inputs/dmr_voice_64ksps.cfile" "$(DMR_REFERENCE_DIR)/results/golden/TS2_full.wav"
	python3 tests/reference.py build-make/dmr_replay "$(DMR_REFERENCE_DIR)" build-make/test_session
else
	python3 tests/reference.py build-make/dmr_replay "$(DMR_REFERENCE_DIR)" --without-audio
endif
endif
-include $(OBJS:.o=.d) build-make/src/rtl_input.d build-make/src/main.d build-make/tests/test_raw.d build-make/tests/test_spectrum.d build-make/tests/test_modulation.d build-make/tests/test_slots.d build-make/tests/test_core.d build-make/tests/test_frontend.d
.PHONY: all test
-include build-make/tests/test_fm_transfer.d build-make/tests/test_fm_residual.d build-make/tests/test_fm_sweep.d build-make/tests/test_fm_spectrum.d build-make/tests/test_fm_scope.d build-make/tests/test_fm_measurement.d build-make/tests/test_symbol_history.d build-make/tests/test_cohort.d

QT_PACKAGES := Qt6Widgets Qt6Multimedia Qt6OpenGLWidgets
QT_LRELEASE ?= $(shell pkg-config --variable=bindir Qt6Core)/lrelease
QT_RCC ?= $(shell pkg-config --variable=libexecdir Qt6Core)/rcc
gui: build-make/dmr_analyzer
build-make/gui/main.o: CPPFLAGS += $(shell pkg-config --cflags $(QT_PACKAGES)) -fPIC
build-make/gui/i18n/%.qm: gui/i18n/%.ts
	@mkdir -p $(@D)
	$(QT_LRELEASE) $< -qm $@
build-make/gui/i18n/translations.cpp: build-make/gui/i18n/dmr_analyzer_de.qm
	printf '%s\n' '<RCC><qresource prefix="/i18n"><file>dmr_analyzer_de.qm</file></qresource></RCC>' > $(@D)/translations.qrc
	$(QT_RCC) --name dmr_translations $(@D)/translations.qrc -o $@
build-make/gui/i18n/translations.o: build-make/gui/i18n/translations.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fPIC -c $< -o $@
build-make/dmr_analyzer: build-make/gui/main.o build-make/gui/session.o build-make/gui/power_calibration.o build-make/gui/i18n/translations.o build-make/src/rtl_input.o build-make/libdmr_core.a
	$(CXX) $(LDFLAGS) $^ $(shell pkg-config --libs $(QT_PACKAGES)) -pthread -ldl -o $@
-include build-make/gui/main.d build-make/gui/session.d build-make/gui/power_calibration.d
.PHONY: gui
build-make/test_session: build-make/tests/test_session.o build-make/gui/session.o build-make/gui/power_calibration.o build-make/src/rtl_input.o build-make/libdmr_core.a
	$(CXX) $(LDFLAGS) $^ -pthread -ldl -o $@
-include build-make/tests/test_session.d
