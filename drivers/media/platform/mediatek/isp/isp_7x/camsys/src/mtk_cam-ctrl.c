// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <linux/list.h>
#include <linux/of.h>
#include <linux/videodev2.h>

#include <media/v4l2-event.h>
#include <media/v4l2-subdev.h>

#include "mtk_cam.h"
#include "mtk_cam-feature.h"
#include "mtk_cam-ctrl.h"
#include "mtk_cam-debug.h"
#include "mtk_cam-pool.h"
#include "mtk_cam-raw.h"

#include "mtk_cam-regs-mt8188.h"
#include "mtk_cam-sv-regs-mt8188.h"

#include "mtk_camera-v4l2-controls.h"

#define SENSOR_SET_DEADLINE_MS  18
#define SENSOR_SET_RESERVED_MS  7
#define SENSOR_SET_DEADLINE_MS_60FPS  6
#define SENSOR_SET_RESERVED_MS_60FPS  6
#define STATE_NUM_AT_SOF 3
#define INITIAL_DROP_FRAME_CNT 1

enum MTK_CAMSYS_STATE_RESULT {
	STATE_RESULT_TRIGGER_CQ = 0,
	STATE_RESULT_PASS_CQ_INIT,
	STATE_RESULT_PASS_CQ_SW_DELAY,
	STATE_RESULT_PASS_CQ_SCQ_DELAY,
	STATE_RESULT_PASS_CQ_HW_DELAY,
};

void state_transition(struct mtk_camsys_ctrl_state *state_entry,
			     enum MTK_CAMSYS_STATE_IDX from,
			     enum MTK_CAMSYS_STATE_IDX to)
{
	if (state_entry->estate == from)
		state_entry->estate = to;
}

static void mtk_cam_event_eos(struct mtk_raw_pipeline *pipeline)
{
	struct v4l2_event event = {
		.type = V4L2_EVENT_EOS,
	};
	v4l2_event_queue(pipeline->subdev.devnode, &event);
}

static void mtk_cam_event_frame_sync(struct mtk_raw_pipeline *pipeline,
				     unsigned int frame_seq_no)
{
	struct v4l2_event event = {
		.type = V4L2_EVENT_FRAME_SYNC,
		.u.frame_sync.frame_sequence = frame_seq_no,
	};
	v4l2_event_queue(pipeline->subdev.devnode, &event);
}

static void mtk_cam_event_request_drained(struct mtk_raw_pipeline *pipeline)
{
	struct v4l2_event event = {
		.type = V4L2_EVENT_REQUEST_DRAINED,
	};
	v4l2_event_queue(pipeline->subdev.devnode, &event);
}

static bool mtk_cam_request_drained(struct mtk_camsys_sensor_ctrl *sensor_ctrl)
{
	struct mtk_cam_ctx *ctx = sensor_ctrl->ctx;
	int sensor_seq_no_next =
		atomic_read(&sensor_ctrl->sensor_request_seq_no) + 1;
	int res = 0;

	if (mtk_cam_is_subsample(ctx))
		sensor_seq_no_next =
			atomic_read(&ctx->sensor_ctrl.isp_enq_seq_no) + 1;

	if (sensor_seq_no_next <= atomic_read(&ctx->enqueued_frame_seq_no))
		res = 1;
	/* Send V4L2_EVENT_REQUEST_DRAINED event */
	if (res == 0) {
		mtk_cam_event_request_drained(ctx->pipe);
		dev_dbg(ctx->cam->dev, "request_drained:(%d)\n",
			sensor_seq_no_next);
	}
	return (res == 0);
}

static bool mtk_cam_req_frame_sync_set(struct mtk_cam_request *req,
				       unsigned int pipe_id, int value)
{
	struct mtk_cam_device *cam =
		container_of(req->req.mdev, struct mtk_cam_device, media_dev);

	dev_info(cam->dev,
		 "%s:%s: pipe(%d) unsupported sensor hardware sync %d\n",
		 __func__, req->req.debug_str, pipe_id, value);

	return false;
}

static bool mtk_cam_req_frame_sync_start(struct mtk_cam_request *req)
{
	/* All ctx with sensor is in ready state */
	struct mtk_cam_device *cam =
		container_of(req->req.mdev, struct mtk_cam_device, media_dev);
	struct mtk_cam_ctx *ctx;
	struct mtk_cam_ctx *sync_ctx[MTKCAM_SUBDEV_MAX];
	unsigned int pipe_id;
	int i, ctx_cnt = 0, synced_cnt = 0;
	bool ret = false;

	/* pick out the used ctxs */
	for (i = 0; i < cam->max_stream_num; i++) {
		if (!(1 << i & req->ctx_used))
			continue;

		sync_ctx[ctx_cnt] = &cam->ctxs[i];
		ctx_cnt++;
	}

	mutex_lock(&req->fs.op_lock);
	if (ctx_cnt > 1) {
		/* multi sensor case */
		req->fs.on_cnt++;
		/* not first time */
		if (req->fs.on_cnt != 1)
			goto EXIT;

		for (i = 0; i < ctx_cnt; i++) {
			ctx = sync_ctx[i];
			spin_lock(&ctx->streaming_lock);
			if (!ctx->streaming) {
				spin_unlock(&ctx->streaming_lock);
				dev_info(cam->dev,
					 "%s: ctx(%d): is streamed off\n",
					 __func__, ctx->stream_id);
				continue;
			}
			pipe_id = ctx->stream_id;
			spin_unlock(&ctx->streaming_lock);

			/* update sensor frame sync */
			if (!ctx->synced) {
				if (mtk_cam_req_frame_sync_set(req, pipe_id, 1))
					ctx->synced = 1;
			} else {
				synced_cnt++;
			}
		}

		/* the prepared sensor is no enough, skip */
		/* frame sync set failed or stream off */
		if (synced_cnt < 2) {
			mtk_cam_fs_reset(&req->fs);
			dev_info(cam->dev, "%s:%s: sensor is not ready\n",
				 __func__, req->req.debug_str);
			goto EXIT;
		}

		dev_dbg(cam->dev, "%s:%s:fs_sync_frame(1): ctxs: 0x%x\n",
			__func__, req->req.debug_str, req->ctx_used);

		ret = true;
		goto EXIT;

	} else if (ctx_cnt == 1) {
		/* single sensor case */
		ctx = sync_ctx[0];
		spin_lock(&ctx->streaming_lock);
		if (!ctx->streaming) {
			spin_unlock(&ctx->streaming_lock);
			dev_info(cam->dev,
				 "%s: ctx(%d): is streamed off\n",
				 __func__, ctx->stream_id);
			goto EXIT;
		}
		pipe_id = ctx->stream_id;
		spin_unlock(&ctx->streaming_lock);

		if (ctx->synced)
			if (mtk_cam_req_frame_sync_set(req, pipe_id, 0))
				ctx->synced = 0;
	}
EXIT:
	dev_dbg(cam->dev, "%s:%s:target/on/off(%d/%d/%d)\n", __func__,
		req->req.debug_str, req->fs.target, req->fs.on_cnt,
		req->fs.off_cnt);
	mutex_unlock(&req->fs.op_lock);
	return ret;
}

static bool mtk_cam_req_frame_sync_end(struct mtk_cam_request *req)
{
	/* All ctx with sensor is not in ready state */
	struct mtk_cam_device *cam =
		container_of(req->req.mdev, struct mtk_cam_device, media_dev);
	bool ret = false;

	mutex_lock(&req->fs.op_lock);
	if (req->fs.target && req->fs.on_cnt) {
		/* check fs on */
		req->fs.off_cnt++;
		if (req->fs.on_cnt != req->fs.target ||
		    req->fs.off_cnt != req->fs.target) {
			/* not the last */
			goto EXIT;
		}
		dev_dbg(cam->dev,
			"%s:%s:fs_sync_frame(0): ctxs: 0x%x\n",
			__func__, req->req.debug_str, req->ctx_used);
		ret = true;
		goto EXIT;
	}
EXIT:
	dev_dbg(cam->dev, "%s:%s:target/on/off(%d/%d/%d)\n", __func__,
		req->req.debug_str, req->fs.target, req->fs.on_cnt,
		req->fs.off_cnt);
	mutex_unlock(&req->fs.op_lock);
	return ret;
}

static void mtk_cam_stream_on(struct mtk_raw_device *raw_dev,
			      struct mtk_cam_ctx *ctx)
{
	spin_lock(&ctx->streaming_lock);
	if (ctx->streaming) {
		stream_on(raw_dev, 1);
	}
	spin_unlock(&ctx->streaming_lock);
}

bool is_first_request_sync(struct mtk_cam_ctx *ctx)
{
	if (ctx->used_raw_num != 0) {
		if (ctx->pipe->feature_active == 0 &&
		    MTK_CAM_INITIAL_REQ_SYNC && ctx->sensor)
			return true;
	}

	return false;
}

static void mtk_cam_m2m_sensor_skip(struct mtk_cam_request_stream_data *data)
{
	struct mtk_cam_request *req = mtk_cam_s_data_get_req(data);
	struct mtk_cam_ctx *ctx = mtk_cam_s_data_get_ctx(data);

	dev_dbg(ctx->cam->dev,
		"%s:%s:ctx(%d):sensor ctrl skip frame_seq_no %d\n",
		__func__, req->req.debug_str,
		ctx->stream_id, data->frame_seq_no);
	state_transition(&data->state, E_STATE_READY, E_STATE_SENSOR);
	mtk_cam_complete_sensor_hdl(data);
}

static int mtk_cam_set_sensor_mstream_exposure(struct mtk_cam_ctx *ctx,
	struct mtk_cam_request_stream_data *req_stream_data)
{
	struct mtk_cam_device *cam = ctx->cam;
	int is_mstream_last_exposure = 0;
	struct mtk_cam_request *req = mtk_cam_s_data_get_req(req_stream_data);
	struct mtk_cam_request_stream_data *last_req_stream_data;

	last_req_stream_data = mtk_cam_req_get_s_data(req, ctx->stream_id, 0);
	if (req_stream_data->frame_seq_no == last_req_stream_data->frame_seq_no)
		is_mstream_last_exposure = 1;

	if (!ctx->sensor) {
		dev_info(cam->dev, "%s: ctx(%d): no sensor found\n",
			 __func__, ctx->stream_id);
	} else {
		struct v4l2_ctrl *ae_shutter_ctrl;
		struct v4l2_ctrl *ae_gain_ctrl;
		int shutter, gain;

		/*
		 * if frame_seq_no == 2 or is_mstream,
		 * middleware may call mtk_cam_set_sensor_mstream_mode(ctx, 1)
		 */

		ae_shutter_ctrl = v4l2_ctrl_find(ctx->sensor->ctrl_handler,
					 V4L2_CID_EXPOSURE);
		if (!ae_shutter_ctrl) {
			dev_info(ctx->cam->dev,
				"no mstream ae shutter ctrl id in %s\n",
				ctx->sensor->name);
			return is_mstream_last_exposure;
		}

		ae_gain_ctrl = v4l2_ctrl_find(ctx->sensor->ctrl_handler,
					 V4L2_CID_ANALOGUE_GAIN);
		if (!ae_gain_ctrl) {
			dev_info(ctx->cam->dev,
				"no mstream ae gain ctrl id in %s\n",
				ctx->sensor->name);
			return is_mstream_last_exposure;
		}

		shutter = req_stream_data->mtk_cam_exposure.shutter;
		gain = req_stream_data->mtk_cam_exposure.gain;

		dev_dbg(ctx->cam->dev,
			"%s exposure:%d gain:%d\n", __func__, shutter, gain);

		/* The gain value is computed through hal3A and transformed by halSensor. A gain value of 0 is expected. */
		if (shutter > 0) {
			v4l2_ctrl_s_ctrl_compound(ae_shutter_ctrl, V4L2_CTRL_TYPE_INTEGER,
						&shutter);
			v4l2_ctrl_s_ctrl_compound(ae_gain_ctrl, V4L2_CTRL_TYPE_INTEGER,
						&gain);
			dev_dbg(ctx->cam->dev, "mstream sensor ae ctrl done\n");
		}
	}

	return is_mstream_last_exposure;
}

static bool mtk_cam_submit_kwork(struct kthread_worker *worker,
				 struct mtk_cam_sensor_work *sensor_work,
				 kthread_work_func_t func)
{
	if (!worker) {
		pr_info("%s: not queue work since kthread_worker is null\n",
			__func__);

		return false;
	}

	if (atomic_read(&sensor_work->is_queued)) {
		pr_info("%s: not queue work since sensor_work is already queued\n",
			__func__);

		return false;
	}

	kthread_init_work(&sensor_work->work, func);
	atomic_set(&sensor_work->is_queued, 1);
	return kthread_queue_work(worker, &sensor_work->work);
}

static void mtk_cam_exp_switch_sensor(
	struct mtk_cam_request_stream_data *data)
{
	struct mtk_cam_request *req = mtk_cam_s_data_get_req(data);
	struct mtk_cam_ctx *ctx = mtk_cam_s_data_get_ctx(data);
	struct mtk_cam_device *cam = ctx->cam;
	unsigned int time_after_sof = 0;

	dev_dbg(cam->dev, "%s:%s:ctx(%d):sensor try set start\n",
		__func__, req->req.debug_str, ctx->stream_id);

	if (mtk_cam_req_frame_sync_start(req))
		dev_dbg(cam->dev, "%s:%s:ctx(%d): sensor ctrl with frame sync - start\n",
			__func__, req->req.debug_str, ctx->stream_id);
	/* request setup*/
	if (data->flags & MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_EN) {
		v4l2_ctrl_request_setup(&req->req, data->sensor->ctrl_handler);
		time_after_sof = ktime_get_boottime_ns() / 1000000 -
					ctx->sensor_ctrl.sof_time;
		dev_dbg(cam->dev, "[SOF+%dms] Sensor request:%d[ctx:%d] setup\n",
			time_after_sof, data->frame_seq_no,
			ctx->stream_id);
	}

	state_transition(&data->state,
		E_STATE_READY, E_STATE_SENSOR);
	if (mtk_cam_req_frame_sync_end(req))
		dev_dbg(cam->dev, "%s:ctx(%d): sensor ctrl with frame sync - stop\n",
			__func__, ctx->stream_id);

	dev_info(cam->dev, "%s:%s:ctx(%d)req(%d):sensor done at SOF+%dms\n",
		 __func__, req->req.debug_str, ctx->stream_id,
		 data->frame_seq_no, time_after_sof);

	mtk_cam_complete_sensor_hdl(data);
}

static void mtk_cam_exp_switch_sensor_worker(struct kthread_work *work)
{
	struct mtk_cam_request_stream_data *data
		= mtk_cam_sensor_work_to_s_data(work);
	struct mtk_cam_request *req = mtk_cam_s_data_get_req(data);
	struct mtk_cam_ctx *ctx = mtk_cam_s_data_get_ctx(data);
	struct mtk_cam_device *cam = ctx->cam;
	unsigned int time_after_sof = 0;

	req = mtk_cam_s_data_get_req(data);
	dev_dbg(cam->dev, "%s:%s:ctx(%d):sensor try set start\n",
		__func__, req->req.debug_str, ctx->stream_id);

	if (mtk_cam_req_frame_sync_start(req))
		dev_dbg(cam->dev,
			"%s:%s:ctx(%d): sensor ctrl with frame sync - start\n",
			__func__, req->req.debug_str, ctx->stream_id);
	/* request setup*/
	if (data->flags & MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_EN) {
		v4l2_ctrl_request_setup(&req->req, data->sensor->ctrl_handler);
		time_after_sof = ktime_get_boottime_ns() / 1000000 -
			ctx->sensor_ctrl.sof_time;
		dev_dbg(cam->dev, "[SOF+%dms] Sensor request:%d[ctx:%d] setup\n",
			time_after_sof, data->frame_seq_no, ctx->stream_id);
	}

	state_transition(&data->state, E_STATE_READY, E_STATE_SENSOR);
	if (mtk_cam_req_frame_sync_end(req))
		dev_dbg(cam->dev,
			"%s:ctx(%d): sensor ctrl with frame sync - stop\n",
			__func__, ctx->stream_id);

	dev_info(cam->dev, "%s:%s:ctx(%d)req(%d):sensor done at SOF+%dms\n",
		 __func__, req->req.debug_str, ctx->stream_id,
		 data->frame_seq_no, time_after_sof);
	mtk_cam_complete_sensor_hdl(data);
}

static int mtk_camsys_exp_switch_cam_mux(struct mtk_raw_device *raw_dev,
	struct mtk_cam_ctx *ctx, struct mtk_cam_request_stream_data *data)
{
	struct mtk_cam_seninf_mux_param param;
	struct mtk_cam_seninf_mux_setting settings[3];
	int type = data->feature.switch_feature_type;
	int config_exposure_num = 3;
	int feature_active;

	/**
	 * To identify the "max" exposure_num, we use
	 * feature_active, not data->feature.raw_feature
	 * since the latter one stores the exposure_num information,
	 * not the max one.
	 */
	if (data->feature.switch_done == 1)
		return 0;
	feature_active = ctx->pipe->feature_active;

	if (type != EXPOSURE_CHANGE_NONE && config_exposure_num == 3) {
		param.settings = &settings[0];
		param.num = 3;
		mtk_cam_seninf_streaming_mux_change(&param);
		data->feature.switch_done = 1;
		dev_info(ctx->cam->dev,
			 "[%s] switch Req:%d, type:%d, cam_mux[0][1][2]:[%d/%d/%d][%d/%d/%d][%d/%d/%d]\n",
			 __func__, data->frame_seq_no, type,
			 settings[0].source, settings[0].camtg, settings[0].enable,
			 settings[1].source, settings[1].camtg, settings[1].enable,
			 settings[2].source, settings[2].camtg, settings[2].enable);
	} else if (type != EXPOSURE_CHANGE_NONE && config_exposure_num == 2) {
		param.settings = &settings[0];
		param.num = 2;
		mtk_cam_seninf_streaming_mux_change(&param);
		data->feature.switch_done = 1;
		dev_info(ctx->cam->dev,
			 "[%s] switch Req:%d, type:%d, cam_mux[0][1]:[%d/%d/%d][%d/%d/%d] ts:%llu\n",
			 __func__, data->frame_seq_no, type,
			 settings[0].source, settings[0].camtg, settings[0].enable,
			 settings[1].source, settings[1].camtg, settings[1].enable,
			 ktime_get_boottime_ns() / 1000);
	}

	return 0;
}

static int mtk_cam_exp_sensor_switch(struct mtk_cam_ctx *ctx,
				     struct mtk_cam_request_stream_data *data)
{
	struct mtk_cam_device *cam = ctx->cam;
	struct mtk_raw_device *raw_dev = get_main_raw_dev(ctx->cam, ctx->pipe);
	int time_after_sof;
	int type = data->feature.switch_feature_type;

	if ((type == EXPOSURE_CHANGE_2_to_1 ||
	     type == EXPOSURE_CHANGE_3_to_1)) {
		mtk_cam_submit_kwork(ctx->sensor_ctrl.sensorsetting_wq,
				     &data->sensor_work,
				     mtk_cam_exp_switch_sensor_worker);
	} else if (type == EXPOSURE_CHANGE_1_to_2 ||
		   type == EXPOSURE_CHANGE_1_to_3) {
		mtk_cam_exp_switch_sensor(data);
		mtk_camsys_exp_switch_cam_mux(raw_dev, ctx, data);
	}
	time_after_sof = ktime_get_boottime_ns() / 1000000 -
		ctx->sensor_ctrl.sof_time;
	dev_dbg(cam->dev,
		"[%s] [SOF+%dms]] ctx:%d, req:%d\n",
		__func__, time_after_sof, ctx->stream_id, data->frame_seq_no);

	return 0;
}

static void mtk_cam_subspl_req_prepare(struct mtk_camsys_sensor_ctrl *sensor_ctrl)
{
	struct mtk_cam_ctx *ctx = sensor_ctrl->ctx;
	struct mtk_cam_device *cam = ctx->cam;
	struct mtk_cam_request_stream_data *data;
	int sensor_seq_no_next =
		atomic_read(&ctx->sensor_ctrl.isp_enq_seq_no) + 1;

	data = mtk_cam_get_req_s_data(ctx, ctx->stream_id, sensor_seq_no_next);
	if (data) {
		if (data->state.estate == E_STATE_READY) {
			dev_dbg(cam->dev, "[%s] sensor_no:%d stream_no:%d\n",
				__func__, sensor_seq_no_next,
				data->frame_seq_no);

			/* EnQ this request's state element to state_list (STATE:READY) */
			spin_lock(&sensor_ctrl->camsys_state_lock);
			list_add_tail(&data->state.state_element,
				      &sensor_ctrl->camsys_state_list);
			state_transition(&data->state,
					 E_STATE_READY, E_STATE_SUBSPL_READY);
			spin_unlock(&sensor_ctrl->camsys_state_lock);
		}
	}
}

static inline bool is_sensor_switch(struct mtk_cam_request_stream_data *s_data)
{
	if (s_data->feature.switch_feature_type &&
	    !mtk_cam_feature_change_is_mstream(s_data->feature.switch_feature_type))
		return true;

	if (s_data->flags & MTK_CAM_REQ_S_DATA_FLAG_SENSOR_MODE_UPDATE_T1) {
		state_transition(&s_data->state, E_STATE_READY, E_STATE_SENSOR);
		return true;
	}

	return false;
}

static void mtk_cam_set_sensor_subspl(struct mtk_cam_request_stream_data *data,
				      struct mtk_camsys_sensor_ctrl *sensor_ctrl)
{
	struct mtk_cam_ctx *ctx = mtk_cam_s_data_get_ctx(data);
	struct mtk_cam_device *cam = ctx->cam;
	struct mtk_cam_request *req = mtk_cam_s_data_get_req(data);
	struct mtk_raw_device *raw_dev = NULL;
	unsigned int time_after_sof = 0;

	dev_dbg(cam->dev, "%s:%s:ctx(%d) req(%d):sensor try set start\n",
		__func__, req->req.debug_str,
		ctx->stream_id, data->frame_seq_no);
	atomic_set(&sensor_ctrl->sensor_request_seq_no,
		   data->frame_seq_no);

	/*
	 * request setup
	 * 1st frame sensor setting in mstream is treated like
	 * normal frame and is set with other settings like max fps.
	 * 2nd is special, only expsure is set.
	 */
	if (data->flags & MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_EN) {
		v4l2_ctrl_request_setup(&req->req,
					data->sensor->ctrl_handler);
		time_after_sof = ktime_get_boottime_ns() / 1000000 -
			ctx->sensor_ctrl.sof_time;
		dev_dbg(cam->dev,
			"[SOF+%dms] Sensor request:%d[ctx:%d] setup\n",
			time_after_sof, data->frame_seq_no,
			ctx->stream_id);
	}
	state_transition(&data->state, E_STATE_SUBSPL_OUTER,
			 E_STATE_SUBSPL_SENSOR);

	if (ctx->used_raw_num) {
		raw_dev = get_main_raw_dev(ctx->cam, ctx->pipe);
		if (atomic_read(&raw_dev->vf_en) == 0 &&
		    ctx->sensor_ctrl.initial_cq_done == 1 &&
		    data->frame_seq_no == 1)
			mtk_cam_stream_on(raw_dev, ctx);
	}

	dev_dbg(cam->dev, "%s:%s:ctx(%d)req(%d):sensor done at SOF+%dms\n",
		__func__, req->req.debug_str, ctx->stream_id,
		data->frame_seq_no, time_after_sof);
	mtk_cam_complete_sensor_hdl(data);
}

void mtk_cam_set_sensor_full(struct mtk_cam_request_stream_data *s_data,
			     struct mtk_camsys_sensor_ctrl *sensor_ctrl)
{
	struct mtk_cam_device *cam;
	struct mtk_cam_ctx *ctx;
	struct mtk_cam_request *req;
	struct mtk_raw_device *raw_dev = NULL;
	unsigned int time_after_sof = 0;
	int is_mstream_last_exposure = 0;

	/* EnQ this request's state element to state_list (STATE:READY) */
	spin_lock(&sensor_ctrl->camsys_state_lock);
	list_add_tail(&s_data->state.state_element,
		      &sensor_ctrl->camsys_state_list);
	atomic_set(&sensor_ctrl->sensor_request_seq_no, s_data->frame_seq_no);
	spin_unlock(&sensor_ctrl->camsys_state_lock);

	if (is_sensor_switch(s_data)) {
		dev_info(sensor_ctrl->ctx->cam->dev,
			 "[TimerIRQ] switch type:%d request:%d - pass sensor\n",
			 s_data->feature.switch_feature_type,
			 s_data->frame_seq_no);
		return;
	}

	if (mtk_cam_is_m2m(sensor_ctrl->ctx)) {
		mtk_cam_m2m_sensor_skip(s_data);
		return;
	}
	/*sensor_worker task*/
	ctx = mtk_cam_s_data_get_ctx(s_data);
	cam = ctx->cam;
	req = mtk_cam_s_data_get_req(s_data);

	dev_dbg(cam->dev, "%s:%s:ctx(%d) req(%d):sensor try set start\n",
		__func__, req->req.debug_str, ctx->stream_id, s_data->frame_seq_no);

	if (ctx->used_raw_num && mtk_cam_req_frame_sync_start(req))
		dev_dbg(cam->dev, "%s:%s:ctx(%d): sensor ctrl with frame sync - start\n",
			__func__, req->req.debug_str, ctx->stream_id);

	if (mtk_cam_is_mstream(ctx))
		is_mstream_last_exposure =
			mtk_cam_set_sensor_mstream_exposure(ctx, s_data);

	/* request setup*/
	/* 1st frame sensor setting in mstream is treated like normal frame and is set with
	 * other settings like max fps.
	 * 2nd is special, only expsure is set.
	 */
	if (!mtk_cam_is_m2m(ctx) && !is_mstream_last_exposure) {
		if (s_data->flags & MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_EN) {
			v4l2_ctrl_request_setup(&req->req,
						s_data->sensor->ctrl_handler);
			time_after_sof =
				ktime_get_boottime_ns() / 1000000 - ctx->sensor_ctrl.sof_time;
			dev_dbg(cam->dev,
				"[SOF+%dms] Sensor request:%d[ctx:%d] setup\n",
				time_after_sof, s_data->frame_seq_no,
				ctx->stream_id);
		}
	}

	if (mtk_cam_is_subsample(ctx))
		state_transition(&s_data->state,
		E_STATE_SUBSPL_OUTER, E_STATE_SUBSPL_SENSOR);
	else
		state_transition(&s_data->state,
		E_STATE_READY, E_STATE_SENSOR);

	if (ctx->used_raw_num && mtk_cam_req_frame_sync_end(req))
		dev_dbg(cam->dev, "%s:ctx(%d): sensor ctrl with frame sync - stop\n",
			__func__, ctx->stream_id);

	if (ctx->used_raw_num) {
		raw_dev = get_main_raw_dev(ctx->cam, ctx->pipe);
		if (atomic_read(&raw_dev->vf_en) == 0 &&
			ctx->sensor_ctrl.initial_cq_done == 1 &&
			s_data->frame_seq_no == 1)
			mtk_cam_stream_on(raw_dev, ctx);
	}

	/*
	 * if MSTREAM_EXPOSURE_CHANGE and EXPOSURE_CHANGE_2_to_1,
	 * middleware may call mtk_cam_set_sensor_mstream_mode(ctx, 0)
	 */

	dev_dbg(cam->dev, "%s:%s:ctx(%d)req(%d):sensor done at SOF+%dms\n",
		__func__, req->req.debug_str, ctx->stream_id,
		s_data->frame_seq_no, time_after_sof);

	mtk_cam_complete_sensor_hdl(s_data);
}

static void mtk_cam_try_set_sensor_subspl(struct mtk_cam_ctx *ctx)
{
	struct mtk_cam_request_stream_data *req_stream_data;
	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	int sensor_seq_no_next =
		atomic_read(&sensor_ctrl->sensor_request_seq_no) + 1;

	dev_dbg(ctx->cam->dev, "[%s:check] sensor_no:%d isp_no:%d\n", __func__,
			sensor_seq_no_next, atomic_read(&sensor_ctrl->isp_request_seq_no));
	req_stream_data = mtk_cam_get_req_s_data(ctx,
			ctx->stream_id, sensor_seq_no_next);

	if (req_stream_data && (sensor_seq_no_next > 1)) {
		if (req_stream_data->state.estate == E_STATE_SUBSPL_OUTER) {
			dev_dbg(ctx->cam->dev, "[%s:setup] sensor_no:%d stream_no:%d\n", __func__,
				sensor_seq_no_next, req_stream_data->frame_seq_no);
			mtk_cam_set_sensor_subspl(req_stream_data, &ctx->sensor_ctrl);
		} else if (req_stream_data->state.estate == E_STATE_SUBSPL_SCQ) {
			dev_dbg(ctx->cam->dev, "[%s:setup:SCQ] sensor_no:%d stream_no:%d\n",
				__func__, sensor_seq_no_next, req_stream_data->frame_seq_no);
		}
	}
}

static void mtk_cam_try_set_sensor(struct mtk_cam_ctx *ctx)
{
	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_cam_device *cam = ctx->cam;
	struct mtk_cam_request_stream_data *req_stream_data;
	struct mtk_camsys_ctrl_state *state_entry;
	struct mtk_cam_request *req;
	int sensor_seq_no_next =
		atomic_read(&sensor_ctrl->sensor_request_seq_no) + 1;
	int time_after_sof = ktime_get_boottime_ns() / 1000000 -
			   ctx->sensor_ctrl.sof_time;
	/*for 1st unsync, sensor setting will be set at enque thread*/
	if (ctx->used_raw_num) {
		if (MTK_CAM_INITIAL_REQ_SYNC == 0 &&
				ctx->pipe->feature_active == 0 &&
				sensor_seq_no_next <= 2) {
			return;
		}
	} else {
		if (MTK_CAM_INITIAL_REQ_SYNC == 0 &&
				sensor_seq_no_next <= 2) {
			return;
		}
	}
	spin_lock(&sensor_ctrl->camsys_state_lock);
	/* Check if previous state was without cq done */
	list_for_each_entry(state_entry, &sensor_ctrl->camsys_state_list,
			    state_element) {
		req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_entry);
		if (req_stream_data->frame_seq_no ==
			atomic_read(&sensor_ctrl->sensor_request_seq_no)) {
			if (state_entry->estate == E_STATE_CQ && USINGSCQ &&
			    req_stream_data->frame_seq_no > INITIAL_DROP_FRAME_CNT) {
				state_entry->estate = E_STATE_CQ_SCQ_DELAY;
				spin_unlock(&sensor_ctrl->camsys_state_lock);
				dev_dbg(ctx->cam->dev,
					 "[%s] SCQ DELAY STATE at SOF+%dms\n", __func__,
					 time_after_sof);
				return;
			} else if (state_entry->estate == E_STATE_CAMMUX_OUTER_CFG) {
				state_entry->estate = E_STATE_CAMMUX_OUTER_CFG_DELAY;
				dev_dbg(ctx->cam->dev,
					"[%s] CAMMUX OUTTER CFG DELAY STATE\n", __func__);
				spin_unlock(&sensor_ctrl->camsys_state_lock);
				return;

			} else if (state_entry->estate <= E_STATE_SENSOR) {
				spin_unlock(&sensor_ctrl->camsys_state_lock);
				dev_dbg(ctx->cam->dev,
					 "[%s] wrong state:%d (sensor workqueue delay)\n",
					 __func__, state_entry->estate);
				return;
			}
		} else if (req_stream_data->frame_seq_no ==
			atomic_read(&sensor_ctrl->sensor_request_seq_no) - 1) {
			if (state_entry->estate < E_STATE_INNER) {
				spin_unlock(&sensor_ctrl->camsys_state_lock);
				dev_dbg(ctx->cam->dev,
					 "[%s] req:%d isn't arrive inner at SOF+%dms\n",
					 __func__, req_stream_data->frame_seq_no, time_after_sof);
				return;
			}
		}
	}
	spin_unlock(&sensor_ctrl->camsys_state_lock);

	/** Frame sync:
	 * make sure the all ctxs of previous request are triggered
	 */
	req_stream_data = mtk_cam_get_req_s_data(ctx, ctx->stream_id,
						 sensor_seq_no_next - 1);
	if (req_stream_data) {
		req = mtk_cam_s_data_get_req(req_stream_data);
		/* fs complete: fs.target <= off and on == off */
		if (!(req->fs.target <= req->fs.off_cnt &&
		      req->fs.off_cnt == req->fs.on_cnt)) {
			dev_info(ctx->cam->dev,
				 "[TimerIRQ] ctx:%d the fs of req(%s/%d) is not completed, target/on/off(%d/%d/%d)\n",
				 ctx->stream_id, req->req.debug_str,
				 sensor_seq_no_next - 1, req->fs.target,
				 req->fs.on_cnt, req->fs.off_cnt);
			return;
		}
	}

	req_stream_data =  mtk_cam_get_req_s_data(ctx, ctx->stream_id, sensor_seq_no_next);
	if (req_stream_data) {
		req = mtk_cam_s_data_get_req(req_stream_data);

		mtk_cam_set_sensor_full(req_stream_data, &ctx->sensor_ctrl);
		dev_dbg(cam->dev,
			"%s:[TimerIRQ [SOF+%dms]:] ctx:%d, sensor_req_seq_no:%d\n",
			__func__, time_after_sof, ctx->stream_id, sensor_seq_no_next);
	} else {
		dev_dbg(cam->dev,
			"%s:[TimerIRQ [SOF+%dms]] ctx:%d, empty req_queue, sensor_req_seq_no:%d\n",
			__func__, time_after_sof, ctx->stream_id,
			atomic_read(&sensor_ctrl->sensor_request_seq_no));
	}
}

static void mtk_cam_sensor_worker_in_sensorctrl(struct kthread_work *work)
{
	struct mtk_camsys_sensor_ctrl *sensor_ctrl =
			container_of(work, struct mtk_camsys_sensor_ctrl, work);
	struct mtk_cam_ctx *ctx;

	ctx = sensor_ctrl->ctx;
	if (mtk_cam_is_subsample(ctx))
		mtk_cam_try_set_sensor_subspl(ctx);
	else
		mtk_cam_try_set_sensor(ctx);
}

bool mtk_cam_submit_kwork_in_sensorctrl(struct kthread_worker *worker,
				 struct mtk_camsys_sensor_ctrl *sensor_ctrl)
{
	if (!worker) {
		pr_info("%s: not queue work since kthread_worker is null\n",
			__func__);

		return false;
	}

	return kthread_queue_work(worker, &sensor_ctrl->work);
}

static enum hrtimer_restart sensor_set_handler(struct hrtimer *t)
{
	struct mtk_camsys_sensor_ctrl *sensor_ctrl =
		container_of(t, struct mtk_camsys_sensor_ctrl,
			     sensor_deadline_timer);

	mtk_cam_submit_kwork_in_sensorctrl(sensor_ctrl->sensorsetting_wq,
				     sensor_ctrl);

	return HRTIMER_NORESTART;
}

static enum hrtimer_restart sensor_deadline_timer_handler(struct hrtimer *t)
{
	unsigned int enq_no, sen_no;
	struct mtk_camsys_sensor_ctrl *sensor_ctrl =
		container_of(t, struct mtk_camsys_sensor_ctrl,
			     sensor_deadline_timer);
	struct mtk_cam_ctx *ctx = sensor_ctrl->ctx;
	struct mtk_cam_device *cam = ctx->cam;
	ktime_t m_kt;
	int time_after_sof = ktime_get_boottime_ns() / 1000000 -
			   sensor_ctrl->sof_time;
	bool drained_res = false;

	sensor_ctrl->sensor_deadline_timer.function = sensor_set_handler;

	m_kt = ktime_set(0, sensor_ctrl->timer_req_sensor * 1000000);

	if (ctx->used_raw_num) {
		/* handle V4L2_EVENT_REQUEST_DRAINED event */
		drained_res = mtk_cam_request_drained(sensor_ctrl);
	}
	if (mtk_cam_is_subsample(ctx)) {
		dev_dbg(cam->dev,
			"[TimerIRQ [SOF+%dms]] ctx:%d, isp_enq_seq_no:%d\n",
			time_after_sof, ctx->stream_id,
			atomic_read(&sensor_ctrl->isp_enq_seq_no));
		return HRTIMER_NORESTART;
	}
	dev_dbg(cam->dev,
			"[TimerIRQ [SOF+%dms]] ctx:%d, sensor_req_seq_no:%d\n",
			time_after_sof, ctx->stream_id,
			atomic_read(&sensor_ctrl->sensor_request_seq_no));
	if (drained_res == 0) {
		sen_no = atomic_read(&sensor_ctrl->sensor_enq_seq_no);
		enq_no = atomic_read(&ctx->enqueued_frame_seq_no);
		if (enq_no == sen_no) {
			mtk_cam_submit_kwork_in_sensorctrl(
			sensor_ctrl->sensorsetting_wq, sensor_ctrl);
			return HRTIMER_NORESTART;
		}
		dev_dbg(cam->dev,
			"[TimerIRQ [SOF+%dms]] ctx:%d, enq:%d/sensor_enq:%d\n",
			time_after_sof, ctx->stream_id, enq_no, sen_no);
	}
	/*using enque timing for sensor setting*/
	if (ctx->used_raw_num) {
		if (ctx->pipe->feature_active == 0) {
			int drained_seq_no =
				atomic_read(&sensor_ctrl->sensor_request_seq_no) + 1;
			atomic_set(&sensor_ctrl->last_drained_seq_no, drained_seq_no);
			return HRTIMER_NORESTART;
		}
	}
	hrtimer_forward_now(&sensor_ctrl->sensor_deadline_timer, m_kt);

	return HRTIMER_RESTART;
}

static void mtk_cam_sof_timer_setup(struct mtk_cam_ctx *ctx)
{
	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	ktime_t m_kt;
	int after_sof_ms = ktime_get_boottime_ns() / 1000000
			- sensor_ctrl->sof_time;

	//sensor_ctrl->sof_time = ktime_get_boottime_ns() / 1000000;
	sensor_ctrl->sensor_deadline_timer.function =
		sensor_deadline_timer_handler;
	sensor_ctrl->ctx = ctx;
	if (after_sof_ms < 0)
		after_sof_ms = 0;
	else if (after_sof_ms > sensor_ctrl->timer_req_event)
		after_sof_ms = sensor_ctrl->timer_req_event - 1;
	m_kt = ktime_set(0, sensor_ctrl->timer_req_event * 1000000
			- after_sof_ms * 1000000);
	hrtimer_start(&sensor_ctrl->sensor_deadline_timer, m_kt,
		      HRTIMER_MODE_REL);
}

static void
mtk_cam_set_timestamp(struct mtk_cam_request_stream_data *stream_data,
		      u64 time_boot,
		      u64 time_mono)
{
	stream_data->timestamp = time_boot;
	stream_data->timestamp_mono = time_mono;
}

static int mtk_camsys_raw_subspl_state_handle(struct mtk_raw_device *raw_dev,
				   struct mtk_camsys_sensor_ctrl *sensor_ctrl,
		struct mtk_camsys_ctrl_state **current_state,
		struct mtk_camsys_irq_info *irq_info)
{
	struct mtk_cam_ctx *ctx = sensor_ctrl->ctx;
	struct mtk_camsys_ctrl_state *state_temp, *state_outer = NULL;
	struct mtk_camsys_ctrl_state *state_ready = NULL;
	struct mtk_camsys_ctrl_state *state_rec[STATE_NUM_AT_SOF];
	struct mtk_cam_request *req;
	struct mtk_cam_request_stream_data *req_stream_data;
	int frame_idx_inner = irq_info->frame_idx_inner;
	int stateidx;
	int que_cnt = 0;
	u64 time_boot = ktime_get_boottime_ns();
	u64 time_mono = ktime_get_ns();
	/* add apply sub sample state list*/
	mtk_cam_subspl_req_prepare(sensor_ctrl);
	/* List state-queue status*/
	spin_lock(&sensor_ctrl->camsys_state_lock);
	list_for_each_entry(state_temp, &sensor_ctrl->camsys_state_list,
			    state_element) {
		req = mtk_cam_ctrl_state_get_req(state_temp);
		req_stream_data = mtk_cam_req_get_s_data(req, ctx->stream_id, 0);
		stateidx = atomic_read(&sensor_ctrl->isp_enq_seq_no) + 1 -
			   req_stream_data->frame_seq_no;
		if (stateidx < STATE_NUM_AT_SOF && stateidx > -1) {
			state_rec[stateidx] = state_temp;
			/* Find outer state element */
			if (state_temp->estate == E_STATE_SUBSPL_SENSOR ||
				state_temp->estate == E_STATE_SUBSPL_OUTER) {
				state_outer = state_temp;
				mtk_cam_set_timestamp(req_stream_data,
						      time_boot, time_mono);
			}
			if (state_temp->estate == E_STATE_SUBSPL_READY ||
				state_temp->estate == E_STATE_SUBSPL_SCQ_DELAY) {
				state_ready = state_temp;
			}
			dev_dbg(raw_dev->dev,
			"[SOF-subsample] STATE_CHECK [N-%d] Req:%d / State:0x%x\n",
			stateidx, req_stream_data->frame_seq_no,
			state_rec[stateidx]->estate);
		}
		/* counter for state queue*/
		que_cnt++;
	}
	spin_unlock(&sensor_ctrl->camsys_state_lock);
	/* HW imcomplete case */
	if (que_cnt >= STATE_NUM_AT_SOF)
		dev_dbg(raw_dev->dev, "[SOF-subsample] HW_DELAY state\n");
	/* Trigger high resolution timer to try sensor setting */
	sensor_ctrl->sof_time = ktime_get_boottime_ns() / 1000000;
	/*check if no dbload happended*/
	if (state_ready && sensor_ctrl->sensorsetting_wq) {
		req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_ready);
		if (atomic_read(&sensor_ctrl->initial_drop_frame_cnt) == 0 &&
			irq_info->frame_idx > frame_idx_inner) {
			dev_info(raw_dev->dev,
				"[SOF-noDBLOAD] HW delay outer_no:%d, inner_idx:%d <= processing_idx:%d,ts:%llu\n",
				req_stream_data->frame_seq_no, frame_idx_inner,
				atomic_read(&sensor_ctrl->isp_request_seq_no),
				irq_info->ts_ns / 1000);
			return STATE_RESULT_PASS_CQ_HW_DELAY;
		}
	}
	mtk_cam_sof_timer_setup(ctx);
	/* Transit outer state to inner state */
	if (state_outer && sensor_ctrl->sensorsetting_wq) {
		req = mtk_cam_ctrl_state_get_req(state_outer);
		req_stream_data = mtk_cam_req_get_s_data(req, ctx->stream_id, 0);
		if (req_stream_data->frame_seq_no == frame_idx_inner) {
			if (frame_idx_inner > atomic_read(&sensor_ctrl->isp_request_seq_no)) {
				if (state_outer->estate == E_STATE_SUBSPL_OUTER) {
					mtk_cam_submit_kwork_in_sensorctrl(
						sensor_ctrl->sensorsetting_wq, sensor_ctrl);
					dev_dbg(raw_dev->dev, "sensor delay to SOF\n");
				}
				state_transition(state_outer, E_STATE_SUBSPL_SENSOR,
						 E_STATE_SUBSPL_INNER);
				atomic_set(&sensor_ctrl->isp_request_seq_no, frame_idx_inner);
				dev_dbg(raw_dev->dev,
					"[SOF-subsample] frame_seq_no:%d, SENSOR/OUTER->INNER state:0x%x\n",
					req_stream_data->frame_seq_no, state_outer->estate);
			}
		}
	}
	/* Initial request case */
	if (atomic_read(&sensor_ctrl->sensor_request_seq_no) <
		INITIAL_DROP_FRAME_CNT) {
		atomic_set(&sensor_ctrl->isp_request_seq_no, frame_idx_inner);
		dev_dbg(raw_dev->dev, "[SOF-subsample] INIT STATE cnt:%d\n", que_cnt);
		if (que_cnt > 0 && state_ready)
			state_transition(state_ready, E_STATE_SUBSPL_READY,
					 E_STATE_SUBSPL_SCQ);
		return STATE_RESULT_PASS_CQ_INIT;
	}
	if (que_cnt > 0 && state_ready) {
		/* CQ triggering judgment*/
		if (state_ready->estate == E_STATE_SUBSPL_READY) {
			*current_state = state_ready;
			return STATE_RESULT_TRIGGER_CQ;
		}
		/* last SCQ triggering delay judgment*/
		if (state_ready->estate == E_STATE_SUBSPL_SCQ_DELAY) {
			dev_dbg(raw_dev->dev, "[SOF-subsample] SCQ_DELAY state:0x%x\n",
				state_ready->estate);
			return STATE_RESULT_PASS_CQ_SCQ_DELAY;
		}
	}

	return STATE_RESULT_PASS_CQ_SW_DELAY;
}

static int mtk_camsys_raw_state_handle(struct mtk_raw_device *raw_dev,
				   struct mtk_camsys_sensor_ctrl *sensor_ctrl,
		struct mtk_camsys_ctrl_state **current_state,
		struct mtk_camsys_irq_info *irq_info)
{
	struct mtk_cam_ctx *ctx = sensor_ctrl->ctx;
	struct mtk_camsys_ctrl_state *state_temp, *state_outer = NULL;
	struct mtk_camsys_ctrl_state *state_inner = NULL;
	struct mtk_camsys_ctrl_state *state_rec[STATE_NUM_AT_SOF];
	struct mtk_cam_request_stream_data *req_stream_data;
	int frame_idx_inner = irq_info->frame_idx_inner;
	int stateidx;
	int que_cnt = 0;
	int write_cnt;
	u64 time_boot = ktime_get_boottime_ns();
	u64 time_mono = ktime_get_ns();
	int working_req_found = 0;
	int switch_type;

	/* List state-queue status*/
	spin_lock(&sensor_ctrl->camsys_state_lock);
	list_for_each_entry(state_temp, &sensor_ctrl->camsys_state_list,
			    state_element) {
		req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_temp);
		stateidx = atomic_read(&sensor_ctrl->sensor_request_seq_no) -
			   req_stream_data->frame_seq_no;
		if (stateidx < STATE_NUM_AT_SOF && stateidx > -1) {
			state_rec[stateidx] = state_temp;
			if (stateidx == 0)
				working_req_found = 1;
			/* Find outer state element */
			if (state_temp->estate == E_STATE_OUTER ||
				state_temp->estate == E_STATE_CAMMUX_OUTER ||
			    state_temp->estate == E_STATE_OUTER_HW_DELAY) {
				state_outer = state_temp;
				mtk_cam_set_timestamp(req_stream_data,
						      time_boot, time_mono);
			}
			/* Find inner state element request*/
			if (state_temp->estate == E_STATE_INNER ||
			    state_temp->estate == E_STATE_INNER_HW_DELAY) {
				state_inner = state_temp;
			}
			dev_dbg(raw_dev->dev,
			"[SOF] STATE_CHECK [N-%d] Req:%d / State:%d\n",
			stateidx, req_stream_data->frame_seq_no,
			state_rec[stateidx]->estate);
		}
		/* counter for state queue*/
		que_cnt++;
	}
	spin_unlock(&sensor_ctrl->camsys_state_lock);
	/* HW imcomplete case */
	if (state_inner) {
		req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_inner);
		write_cnt = (atomic_read(&sensor_ctrl->isp_request_seq_no) / 256)
					* 256 + irq_info->write_cnt;
		if (frame_idx_inner > atomic_read(&sensor_ctrl->isp_request_seq_no) ||
			atomic_read(&req_stream_data->frame_done_work.is_queued) == 1) {
			dev_dbg_ratelimited(raw_dev->dev, "[SOF] frame done work too late frames. req(%d),ts(%llu)\n",
				req_stream_data->frame_seq_no, irq_info->ts_ns / 1000);
		} else if (write_cnt >= req_stream_data->frame_seq_no) {
			dev_info_ratelimited(raw_dev->dev, "[SOF] frame done reading lost %d frames. req(%d),ts(%llu)\n",
				write_cnt - req_stream_data->frame_seq_no + 1,
				req_stream_data->frame_seq_no, irq_info->ts_ns / 1000);
			mtk_cam_set_timestamp(req_stream_data,
						      time_boot - 1000, time_mono - 1000);
			mtk_camsys_frame_done(ctx, write_cnt, ctx->stream_id);
		} else if ((write_cnt >= req_stream_data->frame_seq_no - 1)
			&& irq_info->fbc_cnt == 0) {
			dev_info_ratelimited(raw_dev->dev, "[SOF] frame done reading lost frames. req(%d),ts(%llu)\n",
				req_stream_data->frame_seq_no, irq_info->ts_ns / 1000);
			mtk_cam_set_timestamp(req_stream_data,
						      time_boot - 1000, time_mono - 1000);
			mtk_camsys_frame_done(ctx, write_cnt + 1, ctx->stream_id);
		} else {
			state_transition(state_inner, E_STATE_INNER,
				 E_STATE_INNER_HW_DELAY);
			if (state_outer) {
				state_transition(state_outer, E_STATE_OUTER,
				 E_STATE_OUTER_HW_DELAY);
				state_transition(state_outer, E_STATE_CAMMUX_OUTER,
				 E_STATE_OUTER_HW_DELAY);
			}
			dev_info_ratelimited(raw_dev->dev,
				"[SOF] HW_IMCOMPLETE state cnt(%d,%d),req(%d),ts(%llu)\n",
				write_cnt, irq_info->write_cnt, req_stream_data->frame_seq_no,
				irq_info->ts_ns / 1000);
			return STATE_RESULT_PASS_CQ_HW_DELAY;
		}
	}
	/* Transit outer state to inner state */
	if (state_outer && sensor_ctrl->sensorsetting_wq) {
		req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_outer);
		if (atomic_read(&sensor_ctrl->initial_drop_frame_cnt) == 0 &&
			req_stream_data->frame_seq_no > frame_idx_inner) {
			dev_info(raw_dev->dev,
				"[SOF-noDBLOAD] HW delay outer_no:%d, inner_idx:%d <= processing_idx:%d,ts:%llu\n",
				req_stream_data->frame_seq_no, frame_idx_inner,
				atomic_read(&sensor_ctrl->isp_request_seq_no),
				irq_info->ts_ns / 1000);
			return STATE_RESULT_PASS_CQ_HW_DELAY;
		}

		if (atomic_read(&sensor_ctrl->initial_drop_frame_cnt) == 0 &&
			req_stream_data->frame_seq_no == frame_idx_inner) {
			if (frame_idx_inner > atomic_read(&sensor_ctrl->isp_request_seq_no)) {
				state_transition(state_outer,
						 E_STATE_OUTER_HW_DELAY,
						 E_STATE_INNER_HW_DELAY);
				state_transition(state_outer, E_STATE_OUTER,
						 E_STATE_INNER);
				state_transition(state_outer, E_STATE_CAMMUX_OUTER,
						 E_STATE_INNER);
				atomic_set(&sensor_ctrl->isp_request_seq_no, frame_idx_inner);
				dev_dbg(raw_dev->dev,
					"[SOF-DBLOAD] frame_seq_no:%d, OUTER->INNER state:%d,ts:%llu\n",
					req_stream_data->frame_seq_no, state_outer->estate,
					irq_info->ts_ns / 1000);
			}
		}
	}
	/* Trigger high resolution timer to try sensor setting */
	sensor_ctrl->sof_time = irq_info->ts_ns / 1000000;
	mtk_cam_sof_timer_setup(ctx);
	/* Initial request case - 1st sensor wasn't set yet or initial drop wasn't finished*/
	if (MTK_CAM_INITIAL_REQ_SYNC) {
		if (atomic_read(&sensor_ctrl->sensor_request_seq_no)
			<= INITIAL_DROP_FRAME_CNT ||
			atomic_read(&sensor_ctrl->initial_drop_frame_cnt)) {
			dev_dbg(raw_dev->dev, "[SOF] INIT STATE cnt:%d\n", que_cnt);
			if (que_cnt > 0 && state_rec[0]) {
				state_temp = state_rec[0];
				req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_temp);
				if (req_stream_data->frame_seq_no == 1)
					state_transition(state_temp, E_STATE_SENSOR,
						 E_STATE_OUTER);
			}
			return STATE_RESULT_PASS_CQ_INIT;
		}
	} else {
		if (que_cnt > 1 && state_rec[1]) {
			state_temp = state_rec[1];
			req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_temp);
			if (req_stream_data->frame_seq_no == 1)
				state_transition(state_temp, E_STATE_SENSOR,
					 E_STATE_INNER);
		}
	}
	if (que_cnt > 0) {
		/*handle exposure switch at frame start*/
		if (working_req_found && state_rec[0]) {
			req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_rec[0]);
			switch_type = req_stream_data->feature.switch_feature_type;
			if (switch_type &&
			    req_stream_data->feature.switch_done == 0 &&
			    !mtk_cam_feature_change_is_mstream(switch_type)) {
				int res = 0;

				/* trigger sensor switch and cam mux switch when*/
				if (req_stream_data->feature.switch_prev_frame_done) {
					mtk_cam_exp_sensor_switch(ctx, req_stream_data);
					state_transition(state_rec[0], E_STATE_READY,
							E_STATE_SENSOR);
					*current_state = state_rec[0];
					res = STATE_RESULT_TRIGGER_CQ;
				} else {
					dev_info(raw_dev->dev, "[switch] prev not done :%llu\n",
						irq_info->ts_ns / 1000);
					res = STATE_RESULT_PASS_CQ_SW_DELAY;
				}

				return res;
			}
		}
		if (working_req_found && state_rec[0]) {
			if (state_rec[0]->estate == E_STATE_READY) {
				dev_info(raw_dev->dev, "[SOF] sensor delay ts:%llu\n",
					irq_info->ts_ns / 1000);
				req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_rec[0]);
				req_stream_data->flags |=
					MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_DELAYED;
			}

			if (state_rec[0]->estate == E_STATE_SENINF)
				dev_info(raw_dev->dev, "[SOF] sensor switch delay\n");

			/* CQ triggering judgment*/
			if (state_rec[0]->estate == E_STATE_SENSOR) {
				*current_state = state_rec[0];
				return STATE_RESULT_TRIGGER_CQ;
			}
			/* last SCQ triggering delay judgment*/
			if (state_rec[0]->estate == E_STATE_CQ_SCQ_DELAY) {
				state_transition(state_rec[0], E_STATE_CQ_SCQ_DELAY,
						E_STATE_OUTER);
				dev_info(raw_dev->dev, "[SOF] SCQ_DELAY state:%d ts:%llu\n",
					state_rec[0]->estate, irq_info->ts_ns / 1000);
				return STATE_RESULT_PASS_CQ_SCQ_DELAY;
			}
		} else {
			dev_dbg(raw_dev->dev, "[SOF] working request not found\n");
		}
	}
	return STATE_RESULT_PASS_CQ_SW_DELAY;
}

static bool
mtk_cam_raw_prepare_mstream_frame_done(struct mtk_cam_ctx *ctx,
				       struct mtk_cam_request_stream_data *req_stream_data)
{
	unsigned int frame_undone;
	struct mtk_cam_device *cam;
	struct mtk_cam_request_stream_data *s_data;
	struct mtk_cam_request *state_req;
	struct mtk_camsys_ctrl_state *state_entry;

	cam = ctx->cam;
	state_req = mtk_cam_s_data_get_req(req_stream_data);
	state_entry = &req_stream_data->state;
	s_data = mtk_cam_req_get_s_data(state_req, ctx->stream_id, 0);
	if (mtk_cam_feature_is_mstream(s_data->feature.raw_feature) ||
			mtk_cam_feature_is_mstream_m2m(s_data->feature.raw_feature)) {
		if (req_stream_data->frame_seq_no == s_data->frame_seq_no)
			frame_undone = 0;
		else
			frame_undone = 1;

		dev_dbg(cam->dev,
			"[mstream][SWD] req:%d/state:%d/time:%lld/sync_id:%lld/frame_undone:%d\n",
			req_stream_data->frame_seq_no, state_entry->estate,
			req_stream_data->timestamp, state_req->sync_id,
			frame_undone);

		if (frame_undone)
			return false;
	} else {
		dev_dbg(cam->dev, "[mstream][SWD] req:%d/state:%d/time:%lld/sync_id:%lld\n",
			req_stream_data->frame_seq_no, state_entry->estate,
			req_stream_data->timestamp,
			state_req->sync_id);
	}

	return true;
}

static void mtk_cam_mstream_frame_sync(struct mtk_raw_device *raw_dev,
					struct mtk_cam_ctx *ctx,
					unsigned int dequeued_frame_seq_no)
{
	struct mtk_cam_request *req;

	req = mtk_cam_get_req(ctx, dequeued_frame_seq_no);
	if (req) {
		struct mtk_cam_request_stream_data *s_data =
			mtk_cam_req_get_s_data(req, ctx->stream_id, 0);

		if (mtk_cam_feature_is_mstream(s_data->feature.raw_feature) ||
				mtk_cam_feature_is_mstream_m2m(s_data->feature.raw_feature)) {
			/* report on first exp */
			s_data = mtk_cam_req_get_s_data(req, ctx->stream_id, 1);
			if (dequeued_frame_seq_no == s_data->frame_seq_no) {
				dev_dbg(raw_dev->dev,
					"%s mstream [SOF] with-req frame:%d sof:%d enque_req_cnt:%d\n",
					__func__, dequeued_frame_seq_no,
					req->p_data[ctx->stream_id].req_seq,
					ctx->enqueued_request_cnt);
				ctx->next_sof_mask_frame_seq_no =
					dequeued_frame_seq_no + 1;
				ctx->working_request_seq =
					req->p_data[ctx->stream_id].req_seq;
				mtk_cam_event_frame_sync(ctx->pipe,
					req->p_data[ctx->stream_id].req_seq);
			} else if (dequeued_frame_seq_no ==
				ctx->next_sof_mask_frame_seq_no) {
				dev_dbg(raw_dev->dev, "mstream [SOF-mask] with-req frame:%d working_seq:%d, sof_cnt:%lld\n",
					dequeued_frame_seq_no, ctx->working_request_seq,
					raw_dev->sof_count);
				ctx->next_sof_mask_frame_seq_no = 1;
			} else {
				dev_dbg(raw_dev->dev, "mstream [SOF] with-req frame:%d\n",
					ctx->working_request_seq);
				mtk_cam_event_frame_sync(ctx->pipe,
					ctx->working_request_seq);
			}
		} else {
			/* mstream 1exp case */
			dev_dbg(raw_dev->dev,
					"%s mstream 1-exp [SOF] with-req frame:%d sof:%d enque_req_cnt:%d\n",
					__func__, dequeued_frame_seq_no,
					req->p_data[ctx->stream_id].req_seq,
					ctx->enqueued_request_cnt);
			ctx->working_request_seq =
				req->p_data[ctx->stream_id].req_seq;
			mtk_cam_event_frame_sync(ctx->pipe,
				req->p_data[ctx->stream_id].req_seq);
		}
	} else if (dequeued_frame_seq_no ==
			ctx->next_sof_mask_frame_seq_no) {
		/* when frame request is already remove sof_done case */
		dev_dbg(raw_dev->dev, "mstream [SOF-mask] req-gone frame:%d sof:%d sof_cnt:%lld\n",
			ctx->next_sof_mask_frame_seq_no, ctx->working_request_seq,
			raw_dev->sof_count);
		ctx->next_sof_mask_frame_seq_no = 1;
	} else {
		/* except: keep report current working request sequence */
		dev_dbg(raw_dev->dev, "mstream [SOF] req-gone frame:%d\n",
			ctx->working_request_seq);
		mtk_cam_event_frame_sync(ctx->pipe,
				ctx->working_request_seq);
	}
}

static void mtk_cam_handle_m2m_frame_done(struct mtk_cam_ctx *ctx,
			      unsigned int dequeued_frame_seq_no,
			      unsigned int pipe_id)
{
	struct mtk_raw_device *raw_dev = NULL;
	struct mtk_camsys_ctrl_state *state_temp, *state_inner = NULL;
	struct mtk_camsys_ctrl_state *state_sensor = NULL;
	struct mtk_cam_request *req;
	struct mtk_cam_request_stream_data *req_stream_data;
	struct mtk_cam_working_buf_entry *buf_entry;
	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	dma_addr_t base_addr;
	int que_cnt = 0;
	u64 time_boot = ktime_get_boottime_ns();
	u64 time_mono = ktime_get_ns();
	int dequeue_cnt;

	spin_lock(&ctx->streaming_lock);
	if (!ctx->streaming) {
		dev_dbg(ctx->cam->dev,
			 "%s: skip frame done for stream off ctx:%d\n",
			 __func__, ctx->stream_id);
		spin_unlock(&ctx->streaming_lock);
		return;
	}
	spin_unlock(&ctx->streaming_lock);

	raw_dev = get_main_raw_dev(ctx->cam, ctx->pipe);

	/* Send V4L2_EVENT_FRAME_SYNC event */
	if (mtk_cam_is_mstream_m2m(ctx) || ctx->next_sof_mask_frame_seq_no != 0)
		mtk_cam_mstream_frame_sync(raw_dev, ctx, dequeued_frame_seq_no);
	else
		mtk_cam_event_frame_sync(ctx->pipe, dequeued_frame_seq_no);

	/* No SOF in M2M, so we update ctx's dequeued_frame_seq_no here */
	ctx->dequeued_frame_seq_no = dequeued_frame_seq_no;

	/* List state-queue status*/
	spin_lock(&sensor_ctrl->camsys_state_lock);
	list_for_each_entry(state_temp, &sensor_ctrl->camsys_state_list,
			    state_element) {
		req = mtk_cam_ctrl_state_get_req(state_temp);
		req_stream_data = mtk_cam_req_get_s_data(req, ctx->stream_id, 0);

		if (state_temp->estate == E_STATE_INNER && state_inner == NULL)
			state_inner = state_temp;
		else if (state_temp->estate == E_STATE_SENSOR && state_sensor == NULL)
			state_sensor = state_temp;
		/* counter for state queue*/
		que_cnt++;
	}
	spin_unlock(&sensor_ctrl->camsys_state_lock);

	/* Transit inner state to done state */
	if (state_inner) {
		req = mtk_cam_ctrl_state_get_req(state_inner);
		req_stream_data = mtk_cam_req_get_s_data(req, ctx->stream_id, 0);

		dev_dbg(raw_dev->dev,
			"[M2M P1 Don] req_stream_data->frame_seq_no:%d dequeued_frame_seq_no:%d\n",
			req_stream_data->frame_seq_no, dequeued_frame_seq_no);

		if (req_stream_data->frame_seq_no == dequeued_frame_seq_no) {
			state_transition(state_inner, E_STATE_INNER,
			      E_STATE_DONE_NORMAL);
			atomic_set(&sensor_ctrl->isp_request_seq_no, dequeued_frame_seq_no);
			dev_dbg(raw_dev->dev,
			      "[Frame done] frame_seq_no:%d, INNER->DONE_NORMAL state:%d\n",
			      req_stream_data->frame_seq_no, state_inner->estate);
		}
	}

	req_stream_data = mtk_cam_get_req_s_data(ctx, ctx->stream_id,
						dequeued_frame_seq_no);
	if (mtk_cam_is_mstream_m2m(ctx)) {
		if (mtk_cam_raw_prepare_mstream_frame_done(ctx, req_stream_data)) {
			dequeue_cnt = mtk_cam_dequeue_req_frame(ctx,
					dequeued_frame_seq_no, ctx->stream_id);
		}
	} else {
		dequeue_cnt = mtk_cam_dequeue_req_frame(ctx,
				dequeued_frame_seq_no, ctx->stream_id);
	}
	complete(&ctx->m2m_complete);

	/* apply next composed buffer */
	spin_lock(&ctx->composed_buffer_list.lock);
	dev_dbg(raw_dev->dev,
		"[M2M check next action] que_cnt:%d composed_buffer_list.cnt:%d\n",
		que_cnt, ctx->composed_buffer_list.cnt);

	if (list_empty(&ctx->composed_buffer_list.list)) {
		dev_info(raw_dev->dev,
			"[M2M] no buffer, cq_num:%d, frame_seq:%d, composed_buffer_list.cnt :%d\n",
			ctx->composed_frame_seq_no, dequeued_frame_seq_no,
			ctx->composed_buffer_list.cnt);
		spin_unlock(&ctx->composed_buffer_list.lock);
	} else {
		buf_entry = list_first_entry(&ctx->composed_buffer_list.list,
					     struct mtk_cam_working_buf_entry,
					     list_entry);
		list_del(&buf_entry->list_entry);
		ctx->composed_buffer_list.cnt--;
		spin_unlock(&ctx->composed_buffer_list.lock);
		spin_lock(&ctx->processing_buffer_list.lock);
		list_add_tail(&buf_entry->list_entry,
			      &ctx->processing_buffer_list.list);
		ctx->processing_buffer_list.cnt++;

		dev_dbg(raw_dev->dev,
			"[M2M P1 Don] ctx->processing_buffer_list.cnt:%d\n",
			ctx->processing_buffer_list.cnt);

		spin_unlock(&ctx->processing_buffer_list.lock);

		base_addr = buf_entry->buffer.iova;

		if (state_sensor == NULL) {
			dev_info(raw_dev->dev, "[M2M P1 Don] Invalid state_sensor\n");
			return;
		}

		req = mtk_cam_ctrl_state_get_req(state_sensor);
		req_stream_data = mtk_cam_req_get_s_data(req, ctx->stream_id, 0);
		req_stream_data->timestamp = time_boot;
		req_stream_data->timestamp_mono = time_mono;

		apply_cq(raw_dev, 0, base_addr,
			buf_entry->cq_desc_size,
			buf_entry->cq_desc_offset,
			buf_entry->sub_cq_desc_size,
			buf_entry->sub_cq_desc_offset);
		/* Transit state from Sensor -> CQ */
		if (ctx->sensor) {
			state_transition(state_sensor, E_STATE_SENSOR, E_STATE_CQ);

			dev_dbg(raw_dev->dev,
			"M2M apply_cq [ctx:%d-#%d], CQ-%d, composed:%d, cq_addr:0x%llx\n",
			ctx->stream_id, dequeued_frame_seq_no, req_stream_data->frame_seq_no,
			ctx->composed_frame_seq_no, base_addr);

			dev_dbg(raw_dev->dev,
			"M2M apply_cq: composed_buffer_list.cnt:%d time:%lld, monotime:%lld\n",
			ctx->composed_buffer_list.cnt, req_stream_data->timestamp,
			req_stream_data->timestamp_mono);
		}
	}

	if (dequeue_cnt) {
		mutex_lock(&ctx->cam->queue_lock);
		mtk_cam_dev_req_try_queue(ctx->cam);
		mutex_unlock(&ctx->cam->queue_lock);
	}
}
static bool hdr_apply_cq_at_first_sof(struct mtk_raw_device *raw_dev,
				       struct mtk_camsys_ctrl_state *cur_state,
				       int state_ret)
{
	struct mtk_cam_request_stream_data *s_data;

	/*hd last sof trigger setting enable*/
	if (!cur_state)
		return true;
	s_data = mtk_cam_ctrl_state_to_req_s_data(cur_state);
	if (!s_data)
		return true;

	return true;
}

static void mtk_camsys_raw_frame_start(struct mtk_raw_device *raw_dev,
				       struct mtk_cam_ctx *ctx,
				       struct mtk_camsys_irq_info *irq_info)
{
	unsigned int dequeued_frame_seq_no = irq_info->frame_idx_inner;
	struct mtk_cam_request_stream_data *req_stream_data;
	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_cam_working_buf_entry *buf_entry;
	struct mtk_camsys_ctrl_state *current_state;
	dma_addr_t base_addr;
	enum MTK_CAMSYS_STATE_RESULT state_handle_ret;
	bool is_apply = false;

	/* touch watchdog*/
	if (watchdog_scenario(ctx))
		mtk_ctx_watchdog_kick(ctx);
	/* inner register dequeue number */
	ctx->dequeued_frame_seq_no = dequeued_frame_seq_no;
	/* Send V4L2_EVENT_FRAME_SYNC event */
	if (mtk_cam_is_mstream(ctx) || ctx->next_sof_mask_frame_seq_no != 0) {
		mtk_cam_mstream_frame_sync(raw_dev, ctx, dequeued_frame_seq_no);
	} else {
		/* normal */
		mtk_cam_event_frame_sync(ctx->pipe, dequeued_frame_seq_no);
	}

	/* Find request of this dequeued frame */
	req_stream_data = mtk_cam_get_req_s_data(ctx, ctx->stream_id, dequeued_frame_seq_no);

	/* Detect no frame done and trigger camsys dump for debugging */
	mtk_cam_debug_detect_dequeue_failed(req_stream_data, 30, irq_info, raw_dev);
	if (ctx->sensor) {
		if (mtk_cam_is_subsample(ctx))
			state_handle_ret =
			mtk_camsys_raw_subspl_state_handle(raw_dev, sensor_ctrl,
						&current_state, irq_info);
		else
			state_handle_ret =
			mtk_camsys_raw_state_handle(raw_dev, sensor_ctrl,
						&current_state, irq_info);
		if (state_handle_ret != STATE_RESULT_TRIGGER_CQ) {
			dev_dbg(raw_dev->dev, "[SOF] CQ drop s:%d deq:%d\n",
				state_handle_ret, dequeued_frame_seq_no);

			return;
		}
		if (!hdr_apply_cq_at_first_sof(raw_dev, current_state, state_handle_ret))
			return;
	}
	/* Update CQ base address if needed */
	if (ctx->composed_frame_seq_no <= dequeued_frame_seq_no) {
		dev_info_ratelimited(raw_dev->dev,
			"SOF[ctx:%d-#%d], CQ isn't updated [composed_frame_deq (%d) ts:%llu]\n",
			ctx->stream_id, dequeued_frame_seq_no,
			ctx->composed_frame_seq_no, irq_info->ts_ns / 1000);
		return;
	}
	/* apply next composed buffer */
	spin_lock(&ctx->composed_buffer_list.lock);
	if (list_empty(&ctx->composed_buffer_list.list)) {
		dev_info_ratelimited(raw_dev->dev,
			"SOF_INT_ST, no buffer update, cq_num:%d, frame_seq:%d, ts:%llu\n",
			ctx->composed_frame_seq_no, dequeued_frame_seq_no,
			irq_info->ts_ns / 1000);
		spin_unlock(&ctx->composed_buffer_list.lock);
	} else {
		is_apply = true;
		buf_entry = list_first_entry(&ctx->composed_buffer_list.list,
					     struct mtk_cam_working_buf_entry,
					     list_entry);
		list_del(&buf_entry->list_entry);
		ctx->composed_buffer_list.cnt--;
		spin_unlock(&ctx->composed_buffer_list.lock);
		spin_lock(&ctx->processing_buffer_list.lock);
		list_add_tail(&buf_entry->list_entry,
			      &ctx->processing_buffer_list.list);
		ctx->processing_buffer_list.cnt++;
		spin_unlock(&ctx->processing_buffer_list.lock);
		base_addr = buf_entry->buffer.iova;
		apply_cq(raw_dev, 0, base_addr,
			buf_entry->cq_desc_size,
			buf_entry->cq_desc_offset,
			buf_entry->sub_cq_desc_size,
			buf_entry->sub_cq_desc_offset);

		/* req_stream_data of req_cq*/
		req_stream_data = mtk_cam_ctrl_state_to_req_s_data(current_state);
		/* Transit state from Sensor -> CQ */
		if (ctx->sensor) {
			if (mtk_cam_is_subsample(ctx))
				state_transition(current_state,
				E_STATE_SUBSPL_READY, E_STATE_SUBSPL_SCQ);
			else
				state_transition(current_state,
				E_STATE_SENSOR, E_STATE_CQ);

			dev_dbg(raw_dev->dev,
			"SOF[ctx:%d-#%d], CQ-%d is update, composed:%d, cq_addr:0x%llx, time:%lld, monotime:%lld\n",
			ctx->stream_id, dequeued_frame_seq_no, req_stream_data->frame_seq_no,
			ctx->composed_frame_seq_no, base_addr, req_stream_data->timestamp,
			req_stream_data->timestamp_mono);
		}
	}
}

static void mtk_camsys_raw_m2m_cq_done(struct mtk_raw_device *raw_dev,
				   struct mtk_cam_ctx *ctx,
				   unsigned int frame_seq_no_outer)
{
	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_camsys_ctrl_state *state_entry;
	struct mtk_cam_request *req;
	struct mtk_cam_request_stream_data *req_stream_data;

	if (frame_seq_no_outer == 1)
		stream_on(raw_dev, 1);

	dev_dbg(raw_dev->dev,
		"[M2M CQD] frame_seq_no_outer:%d composed_buffer_list.cnt:%d\n",
		frame_seq_no_outer, ctx->composed_buffer_list.cnt);

	spin_lock(&sensor_ctrl->camsys_state_lock);
	list_for_each_entry(state_entry, &sensor_ctrl->camsys_state_list,
			    state_element) {
		req = mtk_cam_ctrl_state_get_req(state_entry);
		req_stream_data = mtk_cam_req_get_s_data(req, ctx->stream_id, 0);

		if (req_stream_data->frame_seq_no == frame_seq_no_outer) {
			if (frame_seq_no_outer > atomic_read(&sensor_ctrl->isp_request_seq_no)) {
				/**
				 * outer number is 1 more from last SOF's
				 * inner number
				 */
				state_transition(state_entry, E_STATE_CQ,
						E_STATE_OUTER);

				dev_dbg(raw_dev->dev,
					"[M2M CQD] req:%d, CQ->OUTER state:%d\n",
					req_stream_data->frame_seq_no, state_entry->estate);
			}
		}
	}
	spin_unlock(&sensor_ctrl->camsys_state_lock);
}

static void mtk_camsys_raw_cq_done(struct mtk_raw_device *raw_dev,
				   struct mtk_cam_ctx *ctx,
				   unsigned int frame_seq_no_outer)
{
	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_camsys_ctrl_state *state_entry;
	struct mtk_cam_request *req;
	struct mtk_cam_request_stream_data *req_stream_data;
	int feature;
	int toggle_db_check = false;
	int type;

	/* initial CQ done */
	if (raw_dev->sof_count == 0) {
		sensor_ctrl->initial_cq_done = 1;
		req_stream_data = mtk_cam_get_req_s_data(ctx, ctx->stream_id, 1);
		if (req_stream_data->state.estate >= E_STATE_SENSOR ||
			!ctx->sensor) {
			mtk_cam_stream_on(raw_dev, ctx);
		} else {
			dev_dbg(raw_dev->dev,
				"[CQD] 1st sensor not set yet, req:%d, state:%d\n",
				req_stream_data->frame_seq_no, req_stream_data->state.estate);
		}
	}
	/* Legacy CQ done will be always happened at frame done */
	spin_lock(&sensor_ctrl->camsys_state_lock);
	list_for_each_entry(state_entry, &sensor_ctrl->camsys_state_list,
			    state_element) {
		req_stream_data = mtk_cam_ctrl_state_to_req_s_data(state_entry);
		req = req_stream_data->req;
		if (mtk_cam_is_subsample(ctx)) {
			if (raw_dev->sof_count == 0)
				state_transition(state_entry, E_STATE_SUBSPL_READY,
						 E_STATE_SUBSPL_OUTER);
			if (state_entry->estate >= E_STATE_SUBSPL_SCQ &&
				state_entry->estate < E_STATE_SUBSPL_INNER) {
				state_transition(state_entry, E_STATE_SUBSPL_SCQ,
						 E_STATE_SUBSPL_OUTER);
				state_transition(state_entry, E_STATE_SUBSPL_SCQ_DELAY,
						 E_STATE_SUBSPL_OUTER);
				atomic_set(&sensor_ctrl->isp_enq_seq_no,
							req_stream_data->frame_seq_no);
				dev_dbg(raw_dev->dev,
					"[CQD-subsample] req:%d, CQ->OUTER state:0x%x\n",
					req_stream_data->frame_seq_no, state_entry->estate);
			}
		} else if (req_stream_data->frame_seq_no == frame_seq_no_outer) {
			if (frame_seq_no_outer > atomic_read(&sensor_ctrl->isp_request_seq_no)) {
				/**
				 * outer number is 1 more from last SOF's
				 * inner number
				 */
				if (frame_seq_no_outer == 1)
					state_entry->estate = E_STATE_OUTER;
				state_transition(state_entry, E_STATE_CQ,
						 E_STATE_OUTER);
				state_transition(state_entry, E_STATE_CQ_SCQ_DELAY,
						 E_STATE_OUTER);
				state_transition(state_entry, E_STATE_SENINF,
						 E_STATE_OUTER);

				type = req_stream_data->feature.switch_feature_type;
				if (type != 0 && (!mtk_cam_is_mstream(ctx) &&
						!mtk_cam_feature_change_is_mstream(type))) {
					// check if need to tg db
					req_stream_data->feature.switch_curr_setting_done = 1;
					if (!mtk_cam_get_req_s_data(ctx, ctx->stream_id,
						req_stream_data->frame_seq_no - 1)) {
						req_stream_data->feature.switch_prev_frame_done = 1;
						dev_info(raw_dev->dev,
						"[CQD-switch] req:%d, prev frame is done\n",
						req_stream_data->frame_seq_no);
					}

					feature = req_stream_data->feature.raw_feature;
					toggle_db_check =
						req_stream_data->feature.switch_prev_frame_done &&
						req_stream_data->feature.switch_curr_setting_done;

					dev_dbg(raw_dev->dev,
						"[CQD-switch] req:%d type:%d\n",
						req_stream_data->frame_seq_no, type);
				}
				dev_dbg(raw_dev->dev,
					"[CQD] req:%d, CQ->OUTER state:%d\n",
					req_stream_data->frame_seq_no, state_entry->estate);
			}
		}
	}
	spin_unlock(&sensor_ctrl->camsys_state_lock);
}

static void mtk_camsys_raw_m2m_trigger(struct mtk_raw_device *raw_dev,
				   struct mtk_cam_ctx *ctx,
				   unsigned int frame_seq_no_outer)
{

	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_camsys_ctrl_state *state_entry;
	struct mtk_cam_request *req;
	struct mtk_cam_request_stream_data *req_stream_data;
	bool triggered;

	if (!mtk_cam_is_m2m(ctx))
		return;

	if (!mtk_cam_is_mstream_m2m(ctx))
		trigger_rawi(raw_dev, ctx, -1);

	spin_lock(&sensor_ctrl->camsys_state_lock);
	triggered = false;

	list_for_each_entry(state_entry, &sensor_ctrl->camsys_state_list,
			    state_element) {
		int s_data_idx, s_data_num;

		req = mtk_cam_ctrl_state_get_req(state_entry);
		s_data_num = req->p_data[ctx->stream_id].s_data_num;

		for (s_data_idx = 0; s_data_idx < s_data_num; s_data_idx++) {
			req_stream_data = mtk_cam_req_get_s_data(req,
								ctx->stream_id,
								s_data_idx);
			dev_dbg(raw_dev->dev,
				"s_data_idx/s_data_num:%d/%d, req_stream_data->frame_seq_no:%d",
				s_data_idx, s_data_num,
				req_stream_data->frame_seq_no);
			if (req_stream_data->frame_seq_no == frame_seq_no_outer) {
				if (mtk_cam_is_mstream_m2m(ctx)) {
					if (s_data_idx == 0) {
						toggle_db(raw_dev);
						trigger_rawi(raw_dev, ctx,
							MTKCAM_IPI_HW_PATH_OFFLINE_STAGGER);
					} else if (s_data_idx == 1) {
						toggle_db(raw_dev);
						trigger_rawi(raw_dev, ctx,
							MTKCAM_IPI_HW_PATH_OFFLINE_M2M);
					}
				}
				/**
				 * outer number is 1 more from last SOF's
				 * inner number
				 */
				atomic_set(&sensor_ctrl->isp_request_seq_no, frame_seq_no_outer);
				state_transition(state_entry, E_STATE_OUTER,
					E_STATE_INNER);
				dev_dbg(raw_dev->dev,
					"[SW Trigger] req:%d, M2M CQ->INNER state:%d frame_seq_no:%d\n",
					req_stream_data->frame_seq_no,
					state_entry->estate,
					frame_seq_no_outer);
				triggered = true;
				break;
			}
		}
		if (triggered)
			break;
	}
	spin_unlock(&sensor_ctrl->camsys_state_lock);
}

static bool
mtk_camsys_raw_prepare_frame_done(struct mtk_raw_device *raw_dev,
				  struct mtk_cam_ctx *ctx,
				  unsigned int dequeued_frame_seq_no)
{
	struct mtk_cam_device *cam = ctx->cam;
	struct mtk_camsys_sensor_ctrl *camsys_sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_camsys_ctrl_state *state_entry;
	struct mtk_cam_request *state_req;
	struct mtk_cam_request_stream_data *s_data;

	if (!ctx->sensor) {
		dev_info(cam->dev, "%s: no sensor found in ctx:%d, req:%d",
			__func__, ctx->stream_id, dequeued_frame_seq_no);

		return true;
	}

	spin_lock(&camsys_sensor_ctrl->camsys_state_lock);
	/**
	 * Find inner register number's request and transit to
	 * STATE_DONE_xxx
	 */
	list_for_each_entry(state_entry,
			    &camsys_sensor_ctrl->camsys_state_list,
			    state_element) {
		state_req = mtk_cam_ctrl_state_get_req(state_entry);
		s_data = mtk_cam_ctrl_state_to_req_s_data(state_entry);
		if (s_data->frame_seq_no == dequeued_frame_seq_no) {
			if (mtk_cam_is_subsample(ctx)) {
				state_transition(state_entry,
						 E_STATE_SUBSPL_INNER,
						 E_STATE_SUBSPL_DONE_NORMAL);

				dev_dbg(cam->dev, "[SWD-subspl] req:%d/state:0x%x/time:%lld\n",
					s_data->frame_seq_no, state_entry->estate,
					s_data->timestamp);
			} else {
				state_transition(state_entry,
						 E_STATE_INNER_HW_DELAY,
						 E_STATE_DONE_MISMATCH);
				state_transition(state_entry, E_STATE_INNER,
						 E_STATE_DONE_NORMAL);

				if (atomic_read(&camsys_sensor_ctrl->isp_request_seq_no) == 0)
					state_transition(state_entry,
					 E_STATE_CQ,
					 E_STATE_OUTER);

				/* mstream 2 and 1 exposure */
				if ((mtk_cam_feature_is_mstream(
					s_data->feature.raw_feature) ||
					mtk_cam_feature_is_mstream_m2m(
					s_data->feature.raw_feature)) ||
				    ctx->next_sof_mask_frame_seq_no != 0) {
					if (!mtk_cam_raw_prepare_mstream_frame_done
						(ctx, s_data)) {
						spin_unlock(&camsys_sensor_ctrl->camsys_state_lock);
						return false;
					}
				} else {
					dev_dbg(cam->dev,
						"[SWD] req:%d/state:%d/time:%lld/sync_id:%lld\n",
						s_data->frame_seq_no,
						state_entry->estate,
						s_data->timestamp,
						state_req->sync_id);
				}
			}
		}
	}
	spin_unlock(&camsys_sensor_ctrl->camsys_state_lock);

	return true;
}

static void mtk_cam_handle_frame_done(struct mtk_cam_ctx *ctx,
				      unsigned int frame_seq_no,
				      unsigned int pipe_id)
{
	struct mtk_raw_device *raw_dev = NULL;
	bool need_dequeue;

	/**
	 * If ctx is already off, just return; mtk_cam_dev_req_cleanup()
	 * triggered by mtk_cam_vb2_stop_streaming() puts the all media
	 * requests back.
	 */
	spin_lock(&ctx->streaming_lock);
	if (!ctx->streaming) {
		dev_info(ctx->cam->dev,
			 "%s: skip frame done for stream off ctx:%d\n",
			 __func__, ctx->stream_id);
		spin_unlock(&ctx->streaming_lock);
		return;
	}
	spin_unlock(&ctx->streaming_lock);
	raw_dev = get_main_raw_dev(ctx->cam, ctx->pipe);
	need_dequeue =
		mtk_camsys_raw_prepare_frame_done(raw_dev, ctx,
							  frame_seq_no);

	if (!need_dequeue)
		return;

	dev_dbg(ctx->cam->dev, "[%s] job done ctx-%d:pipe-%d:req(%d)\n",
			 __func__, ctx->stream_id, pipe_id, frame_seq_no);
	if (mtk_cam_dequeue_req_frame(ctx, frame_seq_no, pipe_id)) {
		mutex_lock(&ctx->cam->queue_lock);
		mtk_cam_dev_req_try_queue(ctx->cam);
		mutex_unlock(&ctx->cam->queue_lock);
	}
}

void mtk_cam_meta1_done_work(struct work_struct *work)
{
	struct mtk_cam_req_work *meta1_done_work = (struct mtk_cam_req_work *)work;
	struct mtk_cam_request_stream_data *s_data, *s_data_ctx, *s_data_mstream;
	struct mtk_cam_ctx *ctx;
	struct mtk_cam_request *req;
	struct mtk_cam_buffer *buf;
	struct vb2_buffer *vb;
	void *vaddr;
	bool unreliable = false;

	s_data = mtk_cam_req_work_get_s_data(meta1_done_work);
	ctx = mtk_cam_s_data_get_ctx(s_data);
	req = mtk_cam_s_data_get_req(s_data);
	s_data_ctx = mtk_cam_req_get_s_data(req, ctx->stream_id, 0);

	dev_dbg(ctx->cam->dev, "%s: ctx:%d\n", __func__, ctx->stream_id);

	spin_lock(&ctx->streaming_lock);
	if (!ctx->streaming) {
		spin_unlock(&ctx->streaming_lock);
		dev_info(ctx->cam->dev, "%s: skip for stream off ctx:%d\n",
			 __func__, ctx->stream_id);
		return;
	}
	spin_unlock(&ctx->streaming_lock);

	if (!s_data) {
		dev_info(ctx->cam->dev,
			 "%s:ctx(%d): can't get s_data\n",
			 __func__, ctx->stream_id);
		return;
	}

	if (mtk_cam_is_mstream(ctx)) {
		s_data_mstream = mtk_cam_req_get_s_data(req, ctx->stream_id, 1);

		unreliable |= (s_data->flags &
			MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_DELAYED);

		if (s_data_mstream) {
			unreliable |= (s_data_mstream->flags &
				MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_DELAYED);
		}
	}

	/* Copy the meta1 output content to user buffer */
	buf = mtk_cam_s_data_get_vbuf(s_data, MTK_RAW_META_OUT_1);
	if (!buf) {
		dev_info(ctx->cam->dev,
			"ctx(%d): can't get MTK_RAW_META_OUT_1 buf from req(%d)\n",
			ctx->stream_id, s_data->frame_seq_no);
		return;
	}

	vb = &buf->vbb.vb2_buf;
	if (!vb) {
		dev_info(ctx->cam->dev,
			 "%s:ctx(%d): can't get vb2 buf\n",
			 __func__, ctx->stream_id);
		return;
	}

	vaddr = vb2_plane_vaddr(&buf->vbb.vb2_buf, 0);
	if (!vaddr) {
		dev_info(ctx->cam->dev,
			 "%s:ctx(%d): can't get plane_vadd\n",
			 __func__, ctx->stream_id);
		return;
	}

	/* Update the timestamp for the buffer*/
	mtk_cam_s_data_update_timestamp(buf, s_data_ctx);

	/* clean the stream data for req reinit case */
	mtk_cam_s_data_reset_vbuf(s_data, MTK_RAW_META_OUT_1);

	/* Let user get the buffer */
	if (unreliable)
		vb2_buffer_done(&buf->vbb.vb2_buf, VB2_BUF_STATE_ERROR);
	else
		vb2_buffer_done(&buf->vbb.vb2_buf, VB2_BUF_STATE_DONE);

	dev_dbg(ctx->cam->dev, "%s:%s: req(%d) done\n",
		__func__, req->req.debug_str, s_data->frame_seq_no);
}

static void mtk_cam_meta1_done(struct mtk_cam_ctx *ctx,
	unsigned int frame_seq_no,
	unsigned int pipe_id)
{
	struct mtk_cam_request *req;
	struct mtk_cam_request_stream_data *req_stream_data;
	struct mtk_cam_req_work *meta1_done_work;
	struct mtk_camsys_sensor_ctrl *camsys_sensor_ctrl = &ctx->sensor_ctrl;

	req = mtk_cam_get_req(ctx, frame_seq_no);
	if (!req) {
		dev_info(ctx->cam->dev, "%s:ctx-%d:pipe-%d:req(%d) not found!\n",
			__func__, ctx->stream_id, pipe_id, frame_seq_no);
		return;
	}

	req_stream_data = mtk_cam_req_get_s_data(req, pipe_id, 0);
	if (!req_stream_data) {
		dev_info(ctx->cam->dev, "%s:ctx-%d:pipe-%d:s_data not found!\n",
			 __func__, ctx->stream_id, pipe_id);
		return;
	}

	if (!(req_stream_data->flags & MTK_CAM_REQ_S_DATA_FLAG_META1_INDEPENDENT))
		return;

	/* Initial request readout will be delayed 1 frame*/
	if (ctx->sensor) {
		if (atomic_read(&camsys_sensor_ctrl->isp_request_seq_no) == 0 &&
			is_first_request_sync(ctx)) {
			dev_info(ctx->cam->dev,
				"1st META1 done passed for initial request setting\n");
			return;
		}
	}

	meta1_done_work = &req_stream_data->meta1_done_work;
	atomic_set(&meta1_done_work->is_queued, 1);
	queue_work(ctx->frame_done_wq, &meta1_done_work->work);
}

static void mtk_camsys_m2m_frame_done(struct mtk_cam_ctx *ctx,
							unsigned int frame_seq_no,
							unsigned int pipe_id)
{
	struct mtk_cam_req_work *frame_done_work;
	struct mtk_cam_request_stream_data *req_stream_data;

	req_stream_data = mtk_cam_get_req_s_data(ctx, pipe_id, frame_seq_no);
	if (atomic_read(&req_stream_data->frame_done_work.is_queued)) {
		dev_info(ctx->cam->dev,
			"already queue done work %d\n", req_stream_data->frame_seq_no);
		return;
	}

	atomic_set(&req_stream_data->seninf_dump_state, MTK_CAM_REQ_DBGWORK_S_FINISHED);
	atomic_set(&req_stream_data->frame_done_work.is_queued, 1);
	frame_done_work = &req_stream_data->frame_done_work;
	queue_work(ctx->frame_done_wq, &frame_done_work->work);
}

void mtk_cam_frame_done_work(struct work_struct *work)
{
	struct mtk_cam_req_work *frame_done_work = (struct mtk_cam_req_work *)work;
	struct mtk_cam_request_stream_data *req_stream_data;
	struct mtk_cam_ctx *ctx;

	req_stream_data = mtk_cam_req_work_get_s_data(frame_done_work);
	ctx = mtk_cam_s_data_get_ctx(req_stream_data);

	if (mtk_cam_is_m2m(ctx))
		mtk_cam_handle_m2m_frame_done(ctx,
				  req_stream_data->frame_seq_no,
				  req_stream_data->pipe_id);
	else
		mtk_cam_handle_frame_done(ctx,
				  req_stream_data->frame_seq_no,
				  req_stream_data->pipe_id);
}

void mtk_camsys_frame_done(struct mtk_cam_ctx *ctx,
				  unsigned int frame_seq_no,
				  unsigned int pipe_id)
{
	struct mtk_cam_request *req;
	struct mtk_cam_req_work *frame_done_work;
	struct mtk_camsys_sensor_ctrl *camsys_sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_cam_request_stream_data *req_stream_data;

	/* Initial request readout will be delayed 1 frame*/
	if (ctx->sensor) {
		if (atomic_read(&camsys_sensor_ctrl->isp_request_seq_no) == 0 &&
			is_first_request_sync(ctx) &&
			atomic_read(&camsys_sensor_ctrl->initial_drop_frame_cnt)) {
			dev_info(ctx->cam->dev,
					"1st SWD passed for initial request setting\n");
				atomic_dec(&camsys_sensor_ctrl->initial_drop_frame_cnt);
			return;
		}
	}

	req_stream_data = mtk_cam_get_req_s_data(ctx, pipe_id, frame_seq_no);
	if (req_stream_data) {
		req = mtk_cam_s_data_get_req(req_stream_data);
	} else {
		dev_info(ctx->cam->dev, "%s:ctx-%d:pipe-%d:req(%d) not found!\n",
			 __func__, ctx->stream_id, pipe_id, frame_seq_no);
		return;
	}

	if (atomic_read(&req_stream_data->frame_done_work.is_queued)) {
		dev_info(ctx->cam->dev,
			"already queue done work req:%d seq:%d pipe_id:%d\n",
			req_stream_data->frame_seq_no, frame_seq_no, pipe_id);
		return;
	}

	atomic_set(&req_stream_data->seninf_dump_state, MTK_CAM_REQ_DBGWORK_S_FINISHED);
	atomic_set(&req_stream_data->frame_done_work.is_queued, 1);
	frame_done_work = &req_stream_data->frame_done_work;
	queue_work(ctx->frame_done_wq, &frame_done_work->work);
}


void mtk_camsys_state_delete(struct mtk_cam_ctx *ctx,
				struct mtk_camsys_sensor_ctrl *sensor_ctrl,
				struct mtk_cam_request *req)
{
	struct mtk_camsys_ctrl_state *state_entry, *state_entry_prev;
	struct mtk_cam_request_stream_data *s_data;
	struct mtk_camsys_ctrl_state *req_state;
	int state_found = 0;

	if (ctx->sensor) {
		spin_lock(&sensor_ctrl->camsys_state_lock);
		list_for_each_entry_safe(state_entry, state_entry_prev,
				&sensor_ctrl->camsys_state_list,
				state_element) {
			s_data = mtk_cam_req_get_s_data(req, ctx->stream_id, 0);
			req_state = &s_data->state;

			if (state_entry == req_state) {
				list_del(&state_entry->state_element);
				state_found = 1;
			}

			if (mtk_cam_feature_is_mstream(
					s_data->feature.raw_feature) ||
					mtk_cam_feature_is_mstream_m2m(
					s_data->feature.raw_feature)) {
				s_data = mtk_cam_req_get_s_data(req,
								ctx->stream_id, 1);
				req_state = &s_data->state;
				if (state_entry == req_state) {
					list_del(&state_entry->state_element);
					state_found = 1;
				}
			}
		}
		spin_unlock(&sensor_ctrl->camsys_state_lock);
		if (state_found == 0)
			dev_dbg(ctx->cam->dev, "state not found\n");
	}
}

static bool mtk_camsys_is_all_cq_done(struct mtk_cam_ctx *ctx,
	unsigned int pipe_id)
{
	unsigned int all_subdevs = 0;
	bool ret = false;

	spin_lock(&ctx->first_cq_lock);
	if (ctx->is_first_cq_done) {
		ret = true;
		spin_unlock(&ctx->first_cq_lock);
		goto EXIT;
	}

	// update cq done status
	ctx->cq_done_status |= (1 << pipe_id);

	// check cq done status
	if (ctx->used_raw_num)
		all_subdevs |= (1 << ctx->pipe->id);
	if ((ctx->cq_done_status & all_subdevs) == all_subdevs) {
		ctx->is_first_cq_done = 1;
		ret = true;
	}
	spin_unlock(&ctx->first_cq_lock);
	dev_info(ctx->cam->dev, "[1st-CQD] all done:%d, pipe_id:%d (using raw:%d)\n",
		ctx->is_first_cq_done, pipe_id, ctx->used_raw_num);
EXIT:
	return ret;
}

static int mtk_camsys_event_handle_raw(struct mtk_cam_device *cam,
				       unsigned int engine_id,
				       struct mtk_camsys_irq_info *irq_info)
{
	struct mtk_raw_device *raw_dev;
	struct mtk_cam_ctx *ctx;

	raw_dev = dev_get_drvdata(cam->raw.devs[engine_id]);
	ctx = mtk_cam_find_ctx(cam, &raw_dev->pipeline->subdev.entity);
	if (!ctx) {
		dev_dbg(raw_dev->dev, "cannot find ctx\n");
		return -EINVAL;
	}

	/* raw's CQ done */
	if (irq_info->irq_type & (1 << CAMSYS_IRQ_SETTING_DONE)) {

		if (mtk_cam_is_m2m(ctx)) {
			mtk_camsys_raw_m2m_cq_done(raw_dev, ctx, irq_info->frame_idx);
			mtk_camsys_raw_m2m_trigger(raw_dev, ctx, irq_info->frame_idx);
		} else {
			if (mtk_camsys_is_all_cq_done(ctx, ctx->pipe->id))
				mtk_camsys_raw_cq_done(raw_dev, ctx, irq_info->frame_idx);
		}
	}
	/* raw's subsample sensor setting */
	if (irq_info->irq_type & (1 << CAMSYS_IRQ_SUBSAMPLE_SENSOR_SET))
		mtk_cam_submit_kwork_in_sensorctrl(ctx->sensor_ctrl.sensorsetting_wq,
				     &ctx->sensor_ctrl);

	/* raw's DMA done, we only allow AFO done here */
	if (irq_info->irq_type & (1 << CAMSYS_IRQ_AFO_DONE))
		mtk_cam_meta1_done(ctx, ctx->dequeued_frame_seq_no, ctx->stream_id);

	/* raw's SW done */
	if (irq_info->irq_type & (1 << CAMSYS_IRQ_FRAME_DONE)) {

		if (mtk_cam_is_m2m(ctx)) {
			mtk_camsys_m2m_frame_done(ctx, irq_info->frame_idx_inner,
						  ctx->stream_id);
		} else
			mtk_camsys_frame_done(ctx, ctx->dequeued_frame_seq_no,
					      ctx->stream_id);
	}
	/* raw's SOF */
	if (irq_info->irq_type & (1 << CAMSYS_IRQ_FRAME_START)) {
		if (atomic_read(&raw_dev->vf_en) == 0) {
			dev_info(raw_dev->dev, "skip sof event when vf off\n");
			return 0;
		}

		mtk_camsys_raw_frame_start(raw_dev, ctx, irq_info);
	}

	return 0;
}

int mtk_camsys_isr_event(struct mtk_cam_device *cam,
			 enum MTK_CAMSYS_ENGINE_TYPE engine_type,
			 unsigned int engine_id,
			 struct mtk_camsys_irq_info *irq_info)
{
	int ret = 0;

	/**
	 * Here it will be implemented dispatch rules for some scenarios
	 * like twin/m-stream,
	 * such cases that camsys will collect all coworked sub-engine's
	 * signals and trigger some engine of them to do some job
	 * individually.
	 * twin - rawx2
	 */
	switch (engine_type) {
	case CAMSYS_ENGINE_RAW:

		ret = mtk_camsys_event_handle_raw(cam, engine_id, irq_info);

		break;
	case CAMSYS_ENGINE_SENINF:
		if (irq_info->irq_type & (1 << CAMSYS_IRQ_FRAME_DROP))
			dev_info(cam->dev, "MTK_CAMSYS_ENGINE_SENINF_TAG engine:%d type:0x%x\n",
				engine_id, irq_info->irq_type);
		break;
	default:
		break;
	}

	return ret;
}

void mtk_cam_mstream_initial_sensor_setup(struct mtk_cam_request *initial_req,
				  struct mtk_cam_ctx *ctx)
{
	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_cam_request_stream_data *req_stream_data =
		mtk_cam_req_get_s_data(initial_req, ctx->stream_id, 1);
	sensor_ctrl->ctx = ctx;
	req_stream_data->ctx = ctx;
	mtk_cam_set_sensor_full(req_stream_data, &ctx->sensor_ctrl);
	dev_info(ctx->cam->dev, "[mstream] Initial sensor timer setup, seq_no(%d)\n",
				req_stream_data->frame_seq_no);
	if (mtk_cam_is_mstream_m2m(ctx))
		mtk_cam_initial_sensor_setup(initial_req, ctx);
}

void mtk_cam_initial_sensor_setup(struct mtk_cam_request *initial_req,
				  struct mtk_cam_ctx *ctx)
{
	struct mtk_camsys_sensor_ctrl *sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_cam_request_stream_data *req_stream_data;

	sensor_ctrl->ctx = ctx;
	req_stream_data = mtk_cam_req_get_s_data(initial_req, ctx->stream_id, 0);
	req_stream_data->ctx = ctx;
	mtk_cam_set_sensor_full(req_stream_data, &ctx->sensor_ctrl);
	if (mtk_cam_is_subsample(ctx))
		state_transition(&req_stream_data->state,
			E_STATE_READY, E_STATE_SUBSPL_READY);
	dev_info(ctx->cam->dev, "Directly setup sensor req:%d\n",
		req_stream_data->frame_seq_no);
}

static void mtk_cam_complete_hdl(struct mtk_cam_request_stream_data *s_data,
				 struct media_request_object *hdl_obj,
				 char *name)
{
	char *debug_str;
	u64 start, cost;

	debug_str = mtk_cam_s_data_get_dbg_str(s_data);

	start = ktime_get_boottime_ns();
	if (hdl_obj->ops)
		hdl_obj->ops->unbind(hdl_obj);	/* mutex used */
	else
		pr_info("%s:%s:pipe(%d):seq(%d): cannot unbind %s hd\n",
			__func__, debug_str, s_data->pipe_id,
			s_data->frame_seq_no, name);

	cost = ktime_get_boottime_ns() - start;
	if (cost > 1000000)
		pr_info("%s:%s:pipe(%d):seq(%d): complete hdl:%s, cost:%llu ns\n",
			__func__, debug_str, s_data->pipe_id,
			s_data->frame_seq_no, name, cost);
	else
		pr_debug("%s:%s:pipe(%d):seq(%d): complete hdl:%s, cost:%llu ns\n",
			 __func__, debug_str, s_data->pipe_id,
			 s_data->frame_seq_no, name, cost);

	media_request_object_complete(hdl_obj);
}

void mtk_cam_complete_sensor_hdl(struct mtk_cam_request_stream_data *s_data)
{
	if (s_data->flags & MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_EN &&
	    !(s_data->flags & MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_COMPLETE) &&
	    s_data->sensor_hdl_obj) {
		mtk_cam_complete_hdl(s_data, s_data->sensor_hdl_obj, "sensor");
		s_data->flags |= MTK_CAM_REQ_S_DATA_FLAG_SENSOR_HDL_COMPLETE;
	}
}

void mtk_cam_complete_raw_hdl(struct mtk_cam_request_stream_data *s_data)
{
	if ((s_data->flags & MTK_CAM_REQ_S_DATA_FLAG_RAW_HDL_EN) &&
	    !(s_data->flags & MTK_CAM_REQ_S_DATA_FLAG_RAW_HDL_COMPLETE) &&
	    s_data->raw_hdl_obj) {
		mtk_cam_complete_hdl(s_data, s_data->raw_hdl_obj, "raw");
		s_data->flags |= MTK_CAM_REQ_S_DATA_FLAG_RAW_HDL_COMPLETE;
	}
}

void mtk_cam_req_ctrl_setup(struct mtk_raw_pipeline *raw_pipe,
					struct mtk_cam_request *req)
{
	struct mtk_cam_request_stream_data *req_stream_data;

	req_stream_data = mtk_cam_req_get_s_data(req, raw_pipe->id, 0);

	/* request setup*/
	if (req_stream_data->flags & MTK_CAM_REQ_S_DATA_FLAG_RAW_HDL_EN &&
	    !(req_stream_data->flags & MTK_CAM_REQ_S_DATA_FLAG_RAW_HDL_COMPLETE) &&
	    req_stream_data->raw_hdl_obj) {
		dev_dbg(raw_pipe->subdev.v4l2_dev->dev,
			"%s:%s:%s:raw ctrl set start (seq:%d)\n",
			__func__, raw_pipe->subdev.name, req->req.debug_str,
			req_stream_data->frame_seq_no);
		v4l2_ctrl_request_setup(&req->req, &raw_pipe->ctrl_handler);

		mtk_cam_complete_raw_hdl(req_stream_data);
	}
}

static int timer_reqdrained_chk(int fps_ratio, int sub_sample)
{
	int timer_ms = 0;

	if (sub_sample > 0) {
		if (fps_ratio > 1)
			timer_ms = SENSOR_SET_DEADLINE_MS;
		else
			timer_ms = SENSOR_SET_DEADLINE_MS * fps_ratio;
	} else {
		if (fps_ratio > 1)
			timer_ms = SENSOR_SET_DEADLINE_MS / fps_ratio;
		else
			timer_ms = SENSOR_SET_DEADLINE_MS;
	}
	/* earlier request drained event*/
	if (sub_sample == 0 && fps_ratio > 1)
		timer_ms = SENSOR_SET_DEADLINE_MS_60FPS;

	return timer_ms;
}
static int timer_setsensor(int fps_ratio, int sub_sample)
{
	int timer_ms = 0;

	if (sub_sample > 0) {
		if (fps_ratio > 1)
			timer_ms = SENSOR_SET_RESERVED_MS;
		else
			timer_ms = SENSOR_SET_RESERVED_MS * fps_ratio;
	} else {
		if (fps_ratio > 1)
			timer_ms = SENSOR_SET_RESERVED_MS / fps_ratio;
		else
			timer_ms = SENSOR_SET_RESERVED_MS;
	}
	/* faster sensor setting*/
	if (sub_sample == 0 && fps_ratio > 1)
		timer_ms = SENSOR_SET_RESERVED_MS_60FPS;

	return timer_ms;
}

int mtk_camsys_ctrl_start(struct mtk_cam_ctx *ctx)
{
	struct mtk_camsys_sensor_ctrl *camsys_sensor_ctrl = &ctx->sensor_ctrl;
	struct v4l2_subdev_frame_interval fi;
	int fps_factor = 1, sub_ratio = 0;

	if (ctx->used_raw_num) {
		fi.pad = 0;
		v4l2_subdev_call(ctx->sensor, video, g_frame_interval, &fi);
		fps_factor = (fi.interval.numerator > 0) ?
				(fi.interval.denominator / fi.interval.numerator / 30) : 1;
		sub_ratio =
			mtk_cam_get_subsample_ratio(ctx->pipe->res_config.raw_feature);
	}

	camsys_sensor_ctrl->ctx = ctx;
	atomic_set(&camsys_sensor_ctrl->sensor_enq_seq_no, 0);
	atomic_set(&camsys_sensor_ctrl->sensor_request_seq_no, 0);
	atomic_set(&camsys_sensor_ctrl->isp_request_seq_no, 0);
	atomic_set(&camsys_sensor_ctrl->isp_enq_seq_no, 0);
	atomic_set(&camsys_sensor_ctrl->last_drained_seq_no, 0);
	camsys_sensor_ctrl->initial_cq_done = 0;
	camsys_sensor_ctrl->sof_time = 0;
	if (ctx->used_raw_num) {
		if (is_first_request_sync(ctx))
			atomic_set(&camsys_sensor_ctrl->initial_drop_frame_cnt,
				INITIAL_DROP_FRAME_CNT);
		else
			atomic_set(&camsys_sensor_ctrl->initial_drop_frame_cnt, 0);
	}

	camsys_sensor_ctrl->timer_req_event =
		timer_reqdrained_chk(fps_factor, sub_ratio);
	camsys_sensor_ctrl->timer_req_sensor =
		timer_setsensor(fps_factor, sub_ratio);
	INIT_LIST_HEAD(&camsys_sensor_ctrl->camsys_state_list);
	spin_lock_init(&camsys_sensor_ctrl->camsys_state_lock);
	if (ctx->sensor) {
		hrtimer_init(&camsys_sensor_ctrl->sensor_deadline_timer,
			     CLOCK_MONOTONIC, HRTIMER_MODE_REL);
		camsys_sensor_ctrl->sensor_deadline_timer.function =
			sensor_deadline_timer_handler;
		camsys_sensor_ctrl->sensorsetting_wq = &ctx->sensor_worker;
	}
	kthread_init_work(&camsys_sensor_ctrl->work, mtk_cam_sensor_worker_in_sensorctrl);

	dev_info(ctx->cam->dev, "[%s] ctx:%d/raw_dev:0x%x drained/sensor (%d)%d/%d\n",
		__func__, ctx->stream_id, ctx->used_raw_dev, fps_factor,
		camsys_sensor_ctrl->timer_req_event, camsys_sensor_ctrl->timer_req_sensor);

	return 0;
}

void mtk_camsys_ctrl_update(struct mtk_cam_ctx *ctx)
{
	struct mtk_camsys_sensor_ctrl *camsys_sensor_ctrl = &ctx->sensor_ctrl;
	struct v4l2_subdev_frame_interval fi;
	int fps_factor = 1, sub_ratio = 0;

	if (ctx->used_raw_num) {
		fi.pad = 0;
		v4l2_subdev_call(ctx->sensor, video, g_frame_interval, &fi);
		fps_factor = (fi.interval.numerator > 0) ?
				(fi.interval.denominator / fi.interval.numerator / 30) : 1;
		sub_ratio =
			mtk_cam_get_subsample_ratio(ctx->pipe->res_config.raw_feature);
	}

	camsys_sensor_ctrl->timer_req_event =
		timer_reqdrained_chk(fps_factor, sub_ratio);
	camsys_sensor_ctrl->timer_req_sensor =
		timer_setsensor(fps_factor, sub_ratio);

	dev_info(ctx->cam->dev, "[%s] ctx:%d/raw_dev:0x%x drained/sensor (%d)%d/%d\n",
		__func__, ctx->stream_id, ctx->used_raw_dev, fps_factor,
		camsys_sensor_ctrl->timer_req_event, camsys_sensor_ctrl->timer_req_sensor);
}

void mtk_camsys_ctrl_stop(struct mtk_cam_ctx *ctx)
{
	struct mtk_camsys_sensor_ctrl *camsys_sensor_ctrl = &ctx->sensor_ctrl;
	struct mtk_camsys_ctrl_state *state_entry, *state_entry_prev;

	spin_lock(&camsys_sensor_ctrl->camsys_state_lock);
	list_for_each_entry_safe(state_entry, state_entry_prev,
				 &camsys_sensor_ctrl->camsys_state_list,
				 state_element) {
		list_del(&state_entry->state_element);
	}
	spin_unlock(&camsys_sensor_ctrl->camsys_state_lock);
	if (ctx->sensor) {
		hrtimer_cancel(&camsys_sensor_ctrl->sensor_deadline_timer);
		camsys_sensor_ctrl->sensorsetting_wq = NULL;
	}
	kthread_flush_work(&camsys_sensor_ctrl->work);
	if (ctx->used_raw_num)
		mtk_cam_event_eos(ctx->pipe);
	dev_info(ctx->cam->dev, "[%s] ctx:%d/raw_dev:0x%x\n",
		__func__, ctx->stream_id, ctx->used_raw_dev);
}

void mtk_cam_m2m_enter_cq_state(struct mtk_camsys_ctrl_state *ctrl_state)
{
	state_transition(ctrl_state, E_STATE_SENSOR, E_STATE_CQ);
}
