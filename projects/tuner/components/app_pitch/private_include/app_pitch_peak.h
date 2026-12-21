// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * Peak interpolation used by app_pitch. Private to the component; declared here only so the host
 * unit tests can drive it with exact correlation values.
 */
#ifndef APP_PITCH_PEAK_H
#define APP_PITCH_PEAK_H

/**
 * Locate a peak between samples from lags `i - 1`, `i` and `i + 1`.
 *
 * Fits a cosine through the three samples, which is nearly exact for a pure tone and removes the
 * parabola's bias of up to 4 cents at six or seven samples per period. On the broad peaks of
 * low notes the two agree closely. The cosine's height is capped at 1, the most a normalized
 * correlation can reach, because near two samples per period it can claim any height. When no
 * cosine fits, or its offset is not finite or exceeds half a sample, the parabola is used; a top
 * that rounding makes flat yields offset 0 and the sample height.
 *
 * @param nsdf   Correlation by lag; `i - 1` and `i + 1` must be valid indices, and lag `i` must be a
 *               positive local maximum (nsdf[i - 1] < nsdf[i] >= nsdf[i + 1], nsdf[i] > 0).
 * @param i      Lag of the peak sample.
 * @param height Receives the interpolated peak height: finite, at least nsdf[i], and at most
 *               1.25 when nsdf holds correlations (-1 to 1).
 * @return Offset of the true peak from `i`, in samples, finite and within -0.5 to 0.5.
 */
float app_pitch_refine_peak(const float *nsdf, int i, float *height);

#endif
