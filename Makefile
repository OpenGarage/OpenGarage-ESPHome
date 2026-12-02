PYTHON ?= python3

.PHONY: check compile release-bin
check:
	$(PYTHON) -m unittest discover -s tests -v
	$(PYTHON) -m esphome config firmware/opengarage-generic.yaml

compile:
	$(PYTHON) -m esphome compile firmware/opengarage-generic.yaml
	$(PYTHON) tools/check_ota_size.py firmware/.esphome/build/opengarage/.pioenvs/opengarage/firmware.bin


# Prepare the release asset from the same image that passed the build guard.
release-bin: compile
	@test -n "$(RELEASE_BIN)" || { echo "Set RELEASE_BIN to the release .bin path"; exit 1; }
	@set -eu; \
	test ! -d "$(RELEASE_BIN)"; \
	tmp=$$(mktemp "$(RELEASE_BIN).XXXXXX"); \
	trap 'rm -f -- "$$tmp"' EXIT; \
	cp -- firmware/.esphome/build/opengarage/.pioenvs/opengarage/firmware.bin "$$tmp"; \
	$(PYTHON) tools/check_ota_size.py "$$tmp"; \
	chmod 644 "$$tmp"; \
	mv -f -- "$$tmp" "$(RELEASE_BIN)"
	sha256sum "$(RELEASE_BIN)"
