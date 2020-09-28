// SPDX-License-Identifier: MIT
/*
 * Copyright (C) 2019 Google, Inc.
 *
 * Authors:
 * Sean Paul <seanpaul@chromium.org>
 */

#ifndef DP_HDCP_H_
#define DP_HDCP_H_

struct dp_hdcp;
struct dp_parser;
struct drm_dp_aux;

struct dp_hdcp *dp_hdcp_get(struct dp_parser *parser, struct drm_dp_aux *aux);
void dp_hdcp_put(struct dp_hdcp *hdcp);

int dp_hdcp_attach(struct dp_hdcp *hdcp, struct drm_connector *connector);

int dp_hdcp_enable(struct dp_hdcp *hdcp, unsigned int content_type);
int dp_hdcp_disable(struct dp_hdcp *hdcp);

#endif
