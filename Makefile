# Repository checks. Never touches submodule/.
#   make lint    check style and docstrings, change nothing
#   make format  rewrite files to match the style
#   make test    run the Python and C unit tests

CLANG_FORMAT := $(shell command -v clang-format 2>/dev/null || echo xcrun clang-format)

# Tracked and new, unignored files. Files deleted from the working tree are skipped.
FILES := $(shell git ls-files --cached --others --exclude-standard -- '*.py' 'projects/*.c' 'projects/*.h' | while read f; do [ -f "$$f" ] && echo "$$f"; done)
PY_FILES := $(filter %.py,$(FILES))
# Template components are listed in .clang-format-ignore, which clang-format applies.
C_FILES := $(filter %.c %.h,$(FILES))

.PHONY: lint format test
lint:
	ruff check $(PY_FILES)
	ruff format --check $(PY_FILES)
	$(CLANG_FORMAT) --dry-run --Werror $(C_FILES)

format:
	ruff format $(PY_FILES)
	$(CLANG_FORMAT) -i $(C_FILES)

test:
	python3 -m unittest discover -s tests
	$(MAKE) -C projects/tuner/tests
