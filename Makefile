SLOOP := third_party/sloop-fm1
GEN   := build/gen
export SLOOP GEN

ABS_SLOOP := $(abspath $(SLOOP))
ABS_GEN   := $(abspath $(GEN))
HEADERS   := $(addprefix $(GEN)/,felucca_tables.h felucca_samples.h felucca_drumkits.h felucca_fm6.h)

.PHONY: all gen test clean pi pi-image run-pi

all: gen

gen: $(HEADERS)

$(GEN)/felucca_tables.h:    $(SLOOP)/tools/gen_tables.py
$(GEN)/felucca_samples.h:   $(SLOOP)/tools/gen_samples.py
$(GEN)/felucca_drumkits.h:  $(SLOOP)/tools/gen_drumkits.py
$(GEN)/felucca_fm6.h:       $(SLOOP)/tools/gen_fm6_patches.py

$(GEN)/felucca_tables.h:   SCRIPT := gen_tables.py
$(GEN)/felucca_samples.h:  SCRIPT := gen_samples.py
$(GEN)/felucca_drumkits.h: SCRIPT := gen_drumkits.py
$(GEN)/felucca_fm6.h:      SCRIPT := gen_fm6_patches.py

$(HEADERS):
	@mkdir -p $(GEN)
	cd $(ABS_SLOOP) && python3 tools/$(SCRIPT) $(ABS_GEN)/$(notdir $@)

# Later tasks append host test steps here (C tests via pi/Makefile, Python via unittest).
test: gen
	$(MAKE) -C pi test SLOOP=$(ABS_SLOOP) GEN=$(ABS_GEN)
	@if [ -d tools/nxdev/tests ]; then python3 -m unittest discover tools/nxdev/tests; fi

IMAGE := sloopnext/pi-build:3.23
VERSION := $(shell git describe --always --dirty 2>/dev/null || echo unknown)
FOLLOW ?= 1

pi-image:
	@docker image inspect $(IMAGE) >/dev/null 2>&1 || \
	  docker build --platform linux/arm/v6 -t $(IMAGE) -f docker/pi-build.Dockerfile docker

pi: gen pi-image
	docker run --rm --platform linux/arm/v6 -v $(CURDIR):/src -w /src $(IMAGE) \
	  make -C pi cross SLOOP=/src/$(SLOOP) GEN=/src/$(GEN) SLOOPD_VERSION='$(VERSION)'

run-pi: pi
	ssh nextpi 'date -s @$(shell date +%s) >/dev/null; mkdir -p /opt/sloopd'
	rsync -a build/pi/sloopd.stripped nextpi:/opt/sloopd/sloopd
	@if [ -d tools/nxdev ]; then rsync -a --delete tools/nxdev/ nextpi:/opt/sloopd/nxdev/; fi
	rsync -a pi/init.d/sloopd nextpi:/etc/init.d/sloopd
	ssh nextpi chmod 755 /etc/init.d/sloopd /opt/sloopd/sloopd
	ssh nextpi 'test -e /etc/conf.d/sloopd || printf "# SLOOPD_ARGS=\"--demo\"\n" > /etc/conf.d/sloopd; touch /var/log/sloopd.log'
	-ssh nextpi rc-service sloopd restart
	@if [ "$(FOLLOW)" != 0 ]; then ssh nextpi tail -n 20 -f /var/log/sloopd.log; fi

clean:
	rm -rf build
