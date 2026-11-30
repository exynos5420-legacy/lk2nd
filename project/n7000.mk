# SPDX-License-Identifier: BSD-3-Clause
# GT-N7000 bring-up: plain LK + panel console, no lk2nd modules yet.
LOCAL_DIR := $(GET_LOCAL_DIR)

TARGET := n7000

MODULES += app/n7000-bringup

DEBUG := 1
