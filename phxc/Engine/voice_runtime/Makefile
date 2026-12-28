PHXC ?= phxc
PREFIX ?= $(HOME)/.local
LIB := $(PREFIX)/lib/phx/voice
.PHONY: all check sdk install integration
all: voice-run

voice-run: phx_voice.phx requirements.phx turns.phx
	$(PHXC) phx_voice.phx -o $@

test-run: test_voice.phx turns.phx
	$(PHXC) test_voice.phx -o $@

check: voice-run test-run
	./test-run | grep -Fx 'PASS voice'
	node --check audio.mjs
	node --check models.mjs

sdk: package-lock.json package.json
	npm ci --omit=dev --no-audit --no-fund --onnxruntime-node-install-cuda=skip

integration: check
	export PHX_TEST=$$(mktemp -d) && test -d "$$PHX_TEST" && trap 'rm -rf -- "$$PHX_TEST"' EXIT && PHX_INTEGRATION=1 ./test-run | grep -Fx 'PASS voice'

install: check
	install -d "$(LIB)" "$(PREFIX)/bin"
	install -m 755 phx-voice voice-run "$(LIB)/"
	install -m 644 audio.mjs models.mjs package.json package-lock.json "$(LIB)/"
	$(MAKE) -C "$(LIB)" -f "$(CURDIR)/Makefile" sdk
	ln -sfn "$(LIB)/phx-voice" "$(PREFIX)/bin/phx-voice"
