.PHONY: help build start install fmt lint-actions lint-cpp lint-qt prepare-cpp rust-fmt cpp-fmt rust-check cpp-check check

PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin
CPP_FILES := $(shell find qt/cpp -type f \( -name '*.cpp' -o -name '*.h' \))

help:
	@echo "Usage: make [target]"
	@echo ""
	@echo "Targets:"
	@echo "  help          Show this help message"
	@echo "  build         Build the Qt shell"
	@echo "  start         Run the Qt shell"
	@echo "  install       Install the Qt shell (supports DESTDIR and PREFIX)"
	@echo "  fmt           Format Rust and C++ code"
	@echo "  lint-actions  Run zizmor over GitHub Actions"
	@echo "  lint-cpp      Run clang-tidy and qt-kde-lint over the C++ tree"
	@echo "  lint-qt       Run the Qt agent-skills C++ review linter"
	@echo "  check         Format, check, lint and test the code"

build:
	cargo build --release -p ashell-qt

start: build
	./target/release/ashell-qt

install: build
	install -Dm755 target/release/ashell-qt $(DESTDIR)$(BINDIR)/ashell

fmt:
	cargo fmt --all
	clang-format -i $(CPP_FILES)

lint-actions:
	zizmor --offline .

prepare-cpp:
	./scripts/prepare-compile-commands.sh

lint-cpp: prepare-cpp
	./scripts/lint-cpp.sh

lint-qt:
	python3 .agents/skills/qt-cpp-review/references/lint-scripts/qt_review_lint.py --summary $(CPP_FILES)

rust-fmt:
	cargo fmt --all -- --check

cpp-fmt:
	clang-format --dry-run --Werror $(CPP_FILES)

rust-check:
	cargo clippy --workspace --all-targets -- -D warnings
	cargo test --workspace --all-features

cpp-check:
	./scripts/lint-cpp.sh

check:
	./scripts/prepare-compile-commands.sh
	+$(MAKE) -j6 rust-fmt cpp-fmt lint-actions lint-qt rust-check cpp-check
