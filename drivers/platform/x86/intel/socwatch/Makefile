# Makefile for drivers/platform/x86/socwatch

DO_DEBUG_BUILD=0
DO_PROFILING=0

EXTRA_CFLAGS += -DDO_DRIVER_PROFILING=$(DO_PROFILING)


intel_socwatch_driver-y := 	sw_collector.o sw_counter_list.o sw_hardware_io.o sw_ops_provider.o sw_pmt.o sw_trace_notifier_provider.o \
				sw_driver.o sw_internal.o sw_output_buffer.o sw_reader.o sw_tracepoint_handlers.o sw_file_ops.o sw_mem.o \
				sw_pci.o sw_telem.o

obj-$(CONFIG_INTEL_SOCWATCH) += intel_socwatch_driver.o
