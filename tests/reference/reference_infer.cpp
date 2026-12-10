// 测试用参考实现来自 [A]，仅调整了类名、包含路径和说明性注释。
#include "reference_infer.hpp"
#include <opencv2/dnn.hpp>
#include <cmath>

#define BLUE 0
#define RED  1
#define NONE_ 2
#define CURR true
#define NEXT false

ReferenceInfer::ReferenceInfer(
    const std::map<std::string, std::string>& path,
    const std::string& output_format,
    double score_threshold,
    double nms_threshold
) : output_format_(output_format), score_threshold_(score_threshold), nms_threshold_(nms_threshold)
{
    // 从 XML 和 BIN 文件加载模型
    this->model_ = this->core_.read_model(path.at("XML"), path.at("BIN"));

    // 设置输入预处理
    ov::preprocess::PrePostProcessor ppp = ov::preprocess::PrePostProcessor(this->model_);

    ppp.input()
       .tensor()
       .set_element_type(ov::element::u8)
       .set_layout("NHWC")
       .set_color_format(ov::preprocess::ColorFormat::BGR);

    ppp.input()
       .preprocess()
       .convert_element_type(ov::element::f32)
       .convert_color(ov::preprocess::ColorFormat::RGB)
       .scale({255.f, 255.f, 255.f});

    ppp.input()
       .model()
       .set_layout("NCHW");

    // 为有多个输出的模型配置输出处理
    // 设置所有输出张量的元素类型
    for (size_t i = 0; i < this->model_->outputs().size(); i++) {
        ppp.output(i)
           .tensor()
           .set_element_type(ov::element::f32);
    }

    this->model_ = ppp.build();

    // 为指定设备编译模型
    this->compiled_model_ = this->core_.compile_model(this->model_, path.at("DEVICE"));
    this->compiled_model_next_ = this->core_.compile_model(this->model_, path.at("DEVICE"));

    // 创建推理请求
    this->infer_requests_[CURR] = this->compiled_model_.create_infer_request();
    this->infer_requests_[NEXT] = this->compiled_model_next_.create_infer_request();
}

std::vector<ReferenceInfer::Light> ReferenceInfer::infer(
    cv::Mat& src, 
    const cv::Size2d& dst_size, 
    const int&,
    const bool& startup)
{
    // 检查配置是否与模型一致。缩放后的尺寸必须
    // 与模型输入形状完全一致，否则输入张量的内存就不符合要求。
    const ov::Shape model_input_shape = this->compiled_model_.input().get_shape();
    if (model_input_shape.size() != 4) {
        throw std::runtime_error("Unsupported model input rank: expected NCHW (4D)");
    }

    int model_input_h = -1;
    int model_input_w = -1;

    // 编译后的模型输入可能是 NCHW（[N,C,H,W]）或 NHWC（[N,H,W,C]），
    // 具体取决于预处理配置。
    if (model_input_shape[1] == 3) {
        // 输入布局为 NCHW
        model_input_h = static_cast<int>(model_input_shape[2]);
        model_input_w = static_cast<int>(model_input_shape[3]);
    } else if (model_input_shape[3] == 3) {
        // 输入布局为 NHWC
        model_input_h = static_cast<int>(model_input_shape[1]);
        model_input_w = static_cast<int>(model_input_shape[2]);
    } else {
        throw std::runtime_error(
            "Unable to infer input layout from model shape: [" +
            std::to_string(model_input_shape[0]) + "," +
            std::to_string(model_input_shape[1]) + "," +
            std::to_string(model_input_shape[2]) + "," +
            std::to_string(model_input_shape[3]) + "]");
    }
    const int requested_h = static_cast<int>(std::lround(dst_size.height));
    const int requested_w = static_cast<int>(std::lround(dst_size.width));

    if (requested_w != model_input_w || requested_h != model_input_h) {
        throw std::runtime_error(
            "Configured input size (" + std::to_string(requested_w) + "x" + std::to_string(requested_h) +
            ") does not match model input size (" + std::to_string(model_input_w) + "x" +
            std::to_string(model_input_h) + "). Please update input_width/input_height.");
    }

    // 按比例缩放图像并填充边缘
    ReferenceInfer::Resize resize = ReferenceInfer::letterBox(src, dst_size);
    auto *input_data = (uint8_t *)resize.resized_image.data;

    // 创建输入张量
    ov::Tensor input_tensor = ov::Tensor(
        this->compiled_model_.input().get_element_type(),
        this->compiled_model_.input().get_shape(),
        input_data);

    // 使用单个请求执行推理，不使用双缓冲
    this->infer_requests_[CURR].set_input_tensor(input_tensor);
    this->infer_requests_[CURR].infer();  // 同步推理
    
    // 处理启动阶段
    if (startup) {
        return {};
    }

    // 处理输出
    std::vector<float> confidences;
    std::vector<cv::Rect> boxes;
    std::vector<ReferenceInfer::Light> Lights;
    std::vector<int> nms_result;
    ov::Tensor outputTensor = this->infer_requests_[CURR].get_output_tensor(0);

    ov::Shape outputShape = outputTensor.get_shape();
    auto *outputData = outputTensor.data<float>();

    if (outputShape.size() != 3) {
        throw std::runtime_error("Unsupported output tensor rank: expected 3 dimensions");
    }

    if (output_format_ == "legacy27") {
        // 旧版 Katrin 输出形状为 [1, num_boxes, attrs]，属性通常包含
        // 中心坐标、宽高、目标置信度和各类别分数：[x, y, w, h, obj, class_scores...]。
        for (size_t i = 0; i < outputShape[1]; ++i) {
            float* detection = &outputData[i * outputShape[2]];
            const float confidence = detection[4];

            if (confidence < score_threshold_) {
                continue;
            }

            // 沿用原有行为：类别数固定为 9，只保留类别编号 8。
            float* classesConfidence = &detection[5];
            cv::Mat scores(1, 9, CV_32FC1, classesConfidence);

            cv::Point classIdPoint;
            double maxClassConfidence;
            cv::minMaxLoc(scores, nullptr, &maxClassConfidence, nullptr, &classIdPoint);

            if (maxClassConfidence < score_threshold_ || classIdPoint.x != 8) {
                continue;
            }

            ReferenceInfer::Light Light;
            Light.id = classIdPoint.x;
            Light.score = confidence;
            Light.center_point = cv::Point2f(detection[0], detection[1]);
            Light.box = cv::Rect2d(
                detection[0] - detection[2] / 2.,
                detection[1] - detection[3] / 2.,
                detection[2],
                detection[3]);

            Lights.emplace_back(Light);
            confidences.emplace_back(confidence);
            boxes.emplace_back(cv::Rect(
                detection[0] - detection[2] / 2.,
                detection[1] - detection[3] / 2.,
                detection[2],
                detection[3]));
        }
    } else if (output_format_ == "xywh_conf_5xn") {
        // 新版 INT8 输出形状为 [1, 5, num_boxes]，通道为 [x, y, w, h, conf]。
        if (outputShape[1] != 5) {
            throw std::runtime_error("Output shape mismatch for xywh_conf_5xn: expected channel dimension = 5");
        }

        const size_t num_boxes = outputShape[2];
        for (size_t i = 0; i < num_boxes; ++i) {
            const float x = outputData[0 * num_boxes + i];
            const float y = outputData[1 * num_boxes + i];
            const float w = outputData[2 * num_boxes + i];
            const float h = outputData[3 * num_boxes + i];
            const float confidence = outputData[4 * num_boxes + i];

            if (confidence < score_threshold_) {
                continue;
            }

            ReferenceInfer::Light Light;
            // 此输出格式没有类别预测分数，沿用下游兼容的装甲板编号。
            Light.id = 8;
            Light.score = confidence;
            Light.center_point = cv::Point2f(x, y);
            Light.box = cv::Rect2d(
                x - w / 2.0,
                y - h / 2.0,
                w,
                h);

            Lights.emplace_back(Light);
            confidences.emplace_back(confidence);
            boxes.emplace_back(cv::Rect(
                x - w / 2.0,
                y - h / 2.0,
                w,
                h));
        }
    } else {
        throw std::runtime_error("Unknown model_output_format: " + output_format_ +
                                 ". Supported values: legacy27, xywh_conf_5xn");
    }

    // 执行非极大值抑制
    cv::dnn::NMSBoxes(boxes, confidences, score_threshold_, nms_threshold_, nms_result);
    
    std::vector<ReferenceInfer::Light> result;
    for(const int &idx : nms_result) {
        result.emplace_back(ReferenceInfer::Light {
            Lights[idx].id,
            Lights[idx].score,
            Lights[idx].box,
            Lights[idx].center_point
        });
    }

    // 将坐标还原到原图
    fitRec(result, src.size(), dst_size);
    return result;
}

ReferenceInfer::Resize ReferenceInfer::letterBox(cv::Mat& src, const cv::Size2d& dst_size) {
    auto in_h = static_cast<float>(src.rows);
    auto in_w = static_cast<float>(src.cols);
    float out_h = dst_size.height;
    float out_w = dst_size.width;

    float scale = std::min(out_w / in_w, out_h / in_h);

    int mid_h = static_cast<int>(in_h * scale);
    int mid_w = static_cast<int>(in_w * scale);

    // 复制图像，避免修改原图
    cv::Mat resized;
    cv::resize(src, resized, cv::Size(mid_w, mid_h));

    int dh = (static_cast<int>(out_h) - mid_h) / 2;
    int dw = (static_cast<int>(out_w) - mid_w) / 2;

    cv::Mat padded;
    cv::copyMakeBorder(resized, padded, dh, dh, dw, dw, cv::BORDER_CONSTANT, cv::Scalar(114, 114, 114));

    ReferenceInfer::Resize resize;
    resize.resized_image = padded;
    resize.dh = dh;
    resize.dw = dw;
    return resize;
}

void ReferenceInfer::fitRec(
    std::vector<Light>& bboxes, 
    cv::Size2d ori_size, 
    cv::Size2d now_size) 
{
    float scale = std::min(now_size.width / ori_size.width, now_size.height / ori_size.height);
    int dh = (static_cast<int>(now_size.height) - static_cast<int>(ori_size.height * scale)) / 2;
    int dw = (static_cast<int>(now_size.width) - static_cast<int>(ori_size.width * scale)) / 2;

    for (auto& bbox : bboxes) {
        bbox.center_point.x = (bbox.center_point.x - dw) / scale;
        bbox.center_point.y = (bbox.center_point.y - dh) / scale;
        bbox.box.x = (bbox.box.x - dw) / scale;
        bbox.box.y = (bbox.box.y - dh) / scale;
        bbox.box.width = bbox.box.width / scale;
        bbox.box.height = bbox.box.height / scale;
    }
}
