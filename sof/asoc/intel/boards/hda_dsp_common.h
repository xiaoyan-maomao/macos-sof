/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright(c) 2019 Intel Corporation.
 */

/*
 * This file defines helper functions used by multiple
 * Intel HDA based machine drivers.
 */

#ifndef __HDA_DSP_COMMON_H
#define __HDA_DSP_COMMON_H

#include <sound/hda_codec.h>
#include <sound/hda_i915.h>
#include "../../codecs/hdac_hda.h"

#if IS_ENABLED(CONFIG_SND_SOC_SOF_HDA_AUDIO_CODEC)
int hda_dsp_hdmi_build_controls(struct snd_soc_card *card,
				struct snd_soc_component *comp);
#else
/*
 * port 的 HDMI 组件（ehdaudio0D2）是哑组件，没有 hdac_hda_priv/hda_codec
 * （真实现要遍历 hcodec->pcm_list_head + snd_hda_codec_build_controls，
 * 无对象可走）。原本这里 return -EINVAL——sof_es8336_late_probe 最后调用
 * 它，于是 card late_probe 必然 -22 → card probe 失败 → 整个 tplg/DAI
 * 回滚（实测批量 Unregistered DAI 'HDMI 1..3'/'ES8336'/'DMIC..'）。
 * 哑 HDMI 本就没有 controls 可建，"无需建 controls"=成功返回 0。
 */
static inline int hda_dsp_hdmi_build_controls(struct snd_soc_card *card,
					      struct snd_soc_component *comp)
{
	(void)card;
	(void)comp;
	return 0;
}
#endif

#endif /* __HDA_DSP_COMMON_H */
