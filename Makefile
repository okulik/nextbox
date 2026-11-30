SLOOP := third_party/sloop-fm1
GEN   := build/gen
export SLOOP GEN

ABS_SLOOP := $(abspath $(SLOOP))
ABS_GEN   := $(abspath $(GEN))
HEADERS   := $(addprefix $(GEN)/,felucca_tables.h felucca_samples.h felucca_drumkits.h felucca_fm6.h)

.PHONY: all gen test clean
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

clean:
	rm -rf build
