# Zero-setup local C++17 build & test runner (macOS/Linux clang++ / g++)
CXX      := clang++
CXXFLAGS := -std=c++17 -O3 -Wall -Wextra -Wpedantic -Werror -Itools/include

TOOLS_SRCS := $(wildcard tools/src/*.cpp)
TOOLS_OBJS := $(patsubst tools/src/%.cpp,build/obj/tools/%.o,$(TOOLS_SRCS))

LFA_SRCS   := $(wildcard computers/lfa/src/*.cpp)
LFA_OBJS   := $(patsubst computers/lfa/src/%.cpp,build/obj/computers/lfa/%.o,$(LFA_SRCS))

TEST_TOOLS_BIN := build/bin/test_tools
TEST_SIM_BIN   := build/bin/test_simulator
TEST_LFA_BIN   := build/bin/test_lfa_computer

EMXX           := em++
WASM_OUT_JS    := wasm/dist/lfa_computer.js
WASM_EXPORTS   := "['_fia_alloc','_fia_free','_fia_lfa_create','_fia_destroy','_fia_configure','_fia_last_error','_fia_reset','_fia_compute_rgba','_fia_compute_burst_average','_fia_burst_frame_count','_fia_result_vector_count','_fia_result_vector_name','_fia_result_vector_length','_fia_result_vector_ptr']"
WASM_FLAGS     := -std=c++17 -O3 -Itools/include -Icomputers/lfa/include \
                  -sMODULARIZE=1 -sEXPORT_NAME=createFiaLfaModule \
                  -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=33554432 \
                  -sENVIRONMENT=web,worker,node \
                  -sEXPORTED_FUNCTIONS=$(WASM_EXPORTS) \
                  -sEXPORTED_RUNTIME_METHODS="['UTF8ToString','stringToUTF8','lengthBytesUTF8','HEAPU8','HEAPF32']"

.PHONY: all test test_tools test_sim test_lfa wasm wasm_manifest test_wasm eval_corpus eval_guided eval_burst docs serve clean

all: $(TEST_TOOLS_BIN) $(TEST_SIM_BIN) $(TEST_LFA_BIN)

wasm: $(WASM_OUT_JS)

wasm_manifest: wasm
	@python3 -c 'import datetime, hashlib, json, pathlib, subprocess; \
		root = pathlib.Path("."); \
		dist = root / "wasm" / "dist"; \
		js = root / "wasm" / "js"; \
		ver = (root / "VERSION").read_text().strip() if (root / "VERSION").exists() else "0.0.0"; \
		sha = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip(); \
		em_ver = subprocess.check_output(["em++", "--version"], text=True).splitlines()[0].strip(); \
		modules = sorted(p.stem for p in dist.glob("*.wasm") if (dist / f"{p.stem}.js").exists()); \
		files = {}; \
		[files.setdefault(p.relative_to(root / "wasm").as_posix(), hashlib.sha256(p.read_bytes()).hexdigest()) for d in (dist, js) if d.exists() for p in sorted(d.rglob("*")) if p.is_file() and p.name not in ("manifest.json", ".DS_Store") and not p.name.endswith(".map")]; \
		manifest = {"schema_version": 1, "version": ver, "source_commit_sha": sha, "emscripten_version": em_ver, "built_at": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), "modules": modules, "files": files}; \
		(dist / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n"); \
		print(f"Wrote wasm/dist/manifest.json (v{ver}, {len(modules)} module(s), {len(files)} file(s))")'

$(WASM_OUT_JS): $(TOOLS_SRCS) $(LFA_SRCS) $(wildcard tools/include/fia/tools/*.hpp) $(wildcard computers/lfa/include/fia/computers/*.hpp) wasm/src/lfa_wasm_api.cpp
	@mkdir -p $(dir $@)
	$(EMXX) $(WASM_FLAGS) $(TOOLS_SRCS) $(LFA_SRCS) wasm/src/lfa_wasm_api.cpp -o $(WASM_OUT_JS)
	@ls -lh wasm/dist/lfa_computer.*

test_wasm: wasm
	@node tests/wasm/test_lfa_wasm.mjs

eval_corpus: wasm
	@node tests/corpus/run_corpus_eval.mjs

eval_guided: wasm
	@node tests/corpus/build_guided_dataset.mjs
	@node tests/corpus/eval_guided_100.mjs

eval_burst: wasm
	@node tests/corpus/eval_burst_profiles.mjs

docs:
	@Rscript docs/scripts/generate_figures.R
	@node docs/scripts/generate_ext_figures.mjs
	@node docs/scripts/build_pdf.mjs

build/obj/tools/%.o: tools/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/obj/computers/lfa/%.o: computers/lfa/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Icomputers/lfa/include -c $< -o $@

build/obj/corpus/%.o: tests/corpus/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Itests/corpus -c $< -o $@

$(TEST_TOOLS_BIN): $(TOOLS_OBJS) tests/tools/test_tools.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(TOOLS_OBJS) tests/tools/test_tools.cpp -o $@

$(TEST_SIM_BIN): $(TOOLS_OBJS) build/obj/corpus/synthetic_lfa.o tests/corpus/test_simulator.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Itests/corpus $(TOOLS_OBJS) build/obj/corpus/synthetic_lfa.o tests/corpus/test_simulator.cpp -o $@

$(TEST_LFA_BIN): $(TOOLS_OBJS) $(LFA_OBJS) build/obj/corpus/synthetic_lfa.o tests/computers/test_lfa_computer.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Icomputers/lfa/include -Itests/corpus $(TOOLS_OBJS) $(LFA_OBJS) build/obj/corpus/synthetic_lfa.o tests/computers/test_lfa_computer.cpp -o $@

test_tools: $(TEST_TOOLS_BIN)
	@./$(TEST_TOOLS_BIN)

test_sim: $(TEST_SIM_BIN)
	@./$(TEST_SIM_BIN)

test_lfa: $(TEST_LFA_BIN)
	@./$(TEST_LFA_BIN)

test: test_tools test_sim test_lfa

serve:
	@echo "Serving C-Library-FastImageAnalysis at http://localhost:8080/examples/web_demo/"
	@python3 -m http.server 8080

clean:
	rm -rf build
