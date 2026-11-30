LOCAL_DIR := $(GET_LOCAL_DIR)

# shared platform code
OBJS += \
	$(LOCAL_DIR)/debug.o

# platform/init.c is Qualcomm glue (msm headers); non-QCOM platforms set
# PLATFORM_NON_QCOM := 1 and provide their own hooks.
ifneq ($(PLATFORM_NON_QCOM),1)
OBJS += \
	$(LOCAL_DIR)/init.o
endif

