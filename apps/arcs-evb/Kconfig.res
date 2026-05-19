# Resource variant selection for arcs-evb

config APP_MULTI_LANGUAGE
	bool "Enable multi-language (zh-CN + en-GB) resources via ROMFS"
	default n
	depends on ACOMP_WAKEUP_ALGORITHM_TYPE_SINGLE_MIC
	help
	  When enabled, the single-mic build uses res/single-mic-romfs
	  (zh-CN and en-GB resources packed into romfs.bin, selected at
	  runtime by user.locale). When disabled, the single-mic build
	  uses res/single-mic (zh-CN only, with algo/tone laid out
	  directly by the partition table, producing a smaller image).
	  Only available when the single-mic wakeup algorithm
	  (ACOMP_WAKEUP_ALGORITHM_TYPE_SINGLE_MIC) is selected.
