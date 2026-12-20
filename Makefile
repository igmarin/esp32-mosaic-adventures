# Repository checks. Never touches submodule/.
#   make lint    check style and docstrings, change nothing
#   make format  rewrite files to match the style
#   make test    run the Python and C unit tests
#   make coverage  run the C unit tests with clang coverage; fails below the minimum

CLANG_FORMAT := $(shell command -v clang-format 2>/dev/null || echo xcrun clang-format)
# Major version, empty when clang-format is missing. .clang-format-ignore needs 18 or later.
CLANG_FORMAT_MAJOR = $(shell $(CLANG_FORMAT) --version 2>/dev/null | sed -E -n 's/.*version ([0-9]+).*/\1/p')

# Tracked and new, unignored files. Files deleted from the working tree are skipped.
FILES := $(shell git ls-files --cached --others --exclude-standard -- '*.py' 'projects/*.c' 'projects/*.h' | while read f; do [ -f "$$f" ] && echo "$$f"; done)
PY_FILES := $(filter %.py,$(FILES))
# Template components are listed in .clang-format-ignore, which clang-format applies.
C_FILES := $(filter %.c %.h,$(FILES))

.PHONY: lint format test coverage check-clang-format
lint: check-clang-format
	ruff check $(PY_FILES)
	ruff format --check $(PY_FILES)
	$(CLANG_FORMAT) --dry-run --Werror $(C_FILES)

format: check-clang-format
	ruff format $(PY_FILES)
	$(CLANG_FORMAT) -i $(C_FILES)

test:
	python3 -m unittest discover -s tests
	$(MAKE) -C projects/tuner/tests

coverage:
	$(MAKE) -C projects/tuner/tests coverage

check-clang-format:
	@major="$(CLANG_FORMAT_MAJOR)"; \
	if [ -z "$$major" ]; then echo "clang-format not found; install clang-format 18 or later" >&2; exit 1; fi; \
	if [ "$$major" -lt 18 ]; then echo "clang-format $$major found; 18 or later is needed for .clang-format-ignore" >&2; exit 1; fi
