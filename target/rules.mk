LOCAL_DIR := $(GET_LOCAL_DIR)

ifneq ($(PLATFORM_NON_QCOM),1)
OBJS += \
	$(LOCAL_DIR)/init.o \
	$(LOCAL_DIR)/target_display.o
endif
