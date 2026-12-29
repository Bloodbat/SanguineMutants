#include "array"
#include "plugin.hpp"
#include "sanguinecomponents.hpp"
#include "sanguinehelpers.hpp"
#include "sanguinejson.hpp"

#include "distortiones/dsp/distortiones_modulator.h"

#include "warpiescommon.hpp"

#include "warpiespals.hpp"

#pragma GCC diagnostic ignored "-Wclass-memaccess"

using namespace sanguineCommonCode;

struct Distortiones : SanguineModule {
	enum ParamIds {
		PARAM_ALGORITHM,
		PARAM_TIMBRE,
		PARAM_CARRIER,
		PARAM_LEVEL_1,
		PARAM_LEVEL_2,
		PARAM_MODE_SWITCH,
		PARAMS_COUNT
	};
	enum InputIds {
		INPUT_LEVEL_1,
		INPUT_LEVEL_2,
		INPUT_ALGORITHM,
		INPUT_TIMBRE,
		INPUT_CARRIER,
		INPUT_MODULATOR,
		INPUT_MODE,
		INPUTS_COUNT
	};
	enum OutputIds {
		OUTPUT_MODULATOR,
		OUTPUT_AUX,
		OUTPUTS_COUNT
	};
	enum LightIds {
		ENUMS(LIGHT_CARRIER, 2),
		ENUMS(LIGHT_ALGORITHM, 3),
		LIGHT_MODE_SWITCH,
		ENUMS(LIGHT_MODE, warpiescommon::kModeCount),
		ENUMS(LIGHT_CHANNEL_MODE, PORT_MAX_CHANNELS * 3),
		LIGHTS_COUNT
	};

	int featureMode = 0;
	int frames[PORT_MAX_CHANNELS] = {};

	int jitteredLightsFrequency;

	dsp::BooleanTrigger btModeSwitch;
	dsp::ClockDivider lightsDivider;
	distortiones::DistortionesModulator modulators[PORT_MAX_CHANNELS];
	distortiones::ShortFrame inputFrames[PORT_MAX_CHANNELS][warpiescommon::kBlockSize] = {};
	distortiones::ShortFrame outputFrames[PORT_MAX_CHANNELS][warpiescommon::kBlockSize] = {};

	bool bModeSwitchEnabled = false;
	bool bLastInModeSwitch = false;

	bool bNotesModeSelection = false;

	float lastAlgorithmValue = 0.f;

	distortiones::Parameters* parameters[PORT_MAX_CHANNELS];

	float voltagesCarrier[PORT_MAX_CHANNELS] = {};
	float voltagesModulator[PORT_MAX_CHANNELS] = {};
	float voltages1x2[PORT_MAX_CHANNELS] = {};
	float voltagesAux[PORT_MAX_CHANNELS] = {};

	Distortiones() {
		config(PARAMS_COUNT, INPUTS_COUNT, OUTPUTS_COUNT, LIGHTS_COUNT);

		configButton(PARAM_MODE_SWITCH, "Mode select");

		configParam(PARAM_ALGORITHM, 0.f, 8.f, 0.f, "Algorithm");

		configParam(PARAM_CARRIER, 0.f, 3.f, 0.f, "Internal oscillator mode");

		configParam(PARAM_TIMBRE, 0.f, 1.f, 0.5f, "Timbre", "%", 0, 100);

		configParam(PARAM_LEVEL_1, 0.f, 1.f, 0.65f,
					"External oscillator amplitude / internal oscillator frequency", "%", 0, 100);
		configParam(PARAM_LEVEL_2, 0.f, 1.f, 0.65f, "Modulator amplitude", "%", 0, 100);

		configInput(INPUT_LEVEL_1, "Level 1");
		configInput(INPUT_LEVEL_2, "Level 2");
		configInput(INPUT_ALGORITHM, "Algorithm");
		configInput(INPUT_TIMBRE, "Timbre");
		configInput(INPUT_CARRIER, "Carrier");
		configInput(INPUT_MODULATOR, "Modulator");

		configOutput(OUTPUT_MODULATOR, "Modulator");
		configOutput(OUTPUT_AUX, "Auxiliary");

		configInput(INPUT_MODE, "Mode");

		configBypass(INPUT_MODULATOR, OUTPUT_MODULATOR);

		for (int channel = 0; channel < PORT_MAX_CHANNELS; ++channel) {
			memset(static_cast<void*>(&modulators[channel]), 0,
				   sizeof(distortiones::DistortionesModulator));
			modulators[channel].Init(distortiones::kInternalOscillatorSampleRate);
			parameters[channel] = modulators[channel].mutable_parameters();
		}

		featureMode = distortiones::FEATURE_MODE_META;
	}

	void process(const ProcessArgs& args) override {
		using simd::float_4;

		std::array<distortiones::FeatureMode, PORT_MAX_CHANNELS> channelFeatureModes;

		int channelCount = std::max(
			std::max(inputs[INPUT_CARRIER].getChannels(), inputs[INPUT_MODULATOR].getChannels()),
			1);

		outputs[OUTPUT_MODULATOR].setChannels(channelCount);
		outputs[OUTPUT_AUX].setChannels(channelCount);

		int32_t internalOscillator = static_cast<int32_t>(params[PARAM_CARRIER].getValue());

		float algorithmValue = 0.f;

		float knobLevel1 = params[PARAM_LEVEL_1].getValue();
		float knobLevel2 = params[PARAM_LEVEL_2].getValue();

		float knobTimbre = params[PARAM_TIMBRE].getValue();

		float knobAlgorithm = params[PARAM_ALGORITHM].getValue();

		// TODO: FIX ME!!! Mode selection snapping to the wrong value when switching back to mode
		// selection after first time.
		if (btModeSwitch.process(params[PARAM_MODE_SWITCH].getValue())) {
			bModeSwitchEnabled = !bModeSwitchEnabled;

			paramQuantities[PARAM_ALGORITHM]->snapEnabled = bModeSwitchEnabled;

			if (bLastInModeSwitch) {
				params[PARAM_ALGORITHM].setValue(lastAlgorithmValue);
			} else {
				params[PARAM_ALGORITHM].setValue(featureMode);
			}

			bLastInModeSwitch = bModeSwitchEnabled;
		}

		if (!bModeSwitchEnabled) {
			lastAlgorithmValue = knobAlgorithm;
			algorithmValue = lastAlgorithmValue / 8.f;
		}

		channelFeatureModes.fill(static_cast<distortiones::FeatureMode>(featureMode));

		if (inputs[INPUT_MODE].isConnected()) {
			for (int channel = 0; channel < channelCount; channel += 4) {
				float_4 modeVoltages;

				modeVoltages = inputs[INPUT_MODE].getPolyVoltageSimd<float_4>(channel);

				if (bNotesModeSelection) {
					modeVoltages *= 12.f;
					modeVoltages = simd::round(modeVoltages);
				}

				modeVoltages = simd::clamp(modeVoltages, 0.f, 8.f);

				channelFeatureModes[channel] =
					static_cast<distortiones::FeatureMode>(modeVoltages[0]);
				channelFeatureModes[channel + 1] =
					static_cast<distortiones::FeatureMode>(modeVoltages[1]);
				channelFeatureModes[channel + 2] =
					static_cast<distortiones::FeatureMode>(modeVoltages[2]);
				channelFeatureModes[channel + 3] =
					static_cast<distortiones::FeatureMode>(modeVoltages[3]);
			}
		}

		for (int channel = 0; channel < channelCount; ++channel) {
			modulators[channel].set_feature_mode(channelFeatureModes[channel]);

			parameters[channel]->carrier_shape = internalOscillator;

			// Buffer loop
			if (++frames[channel] >= warpiescommon::kBlockSize) {
				frames[channel] = 0;

				// LEVEL1 and LEVEL2 normalized values from cv_scaler.cc and a PR by Brian Head to
				// AI's repository.
				float_4 inVoltages = {inputs[INPUT_LEVEL_1].getNormalPolyVoltage(5.f, channel),
									  inputs[INPUT_LEVEL_2].getNormalPolyVoltage(5.f, channel),
									  inputs[INPUT_ALGORITHM].getPolyVoltage(channel),
									  inputs[INPUT_TIMBRE].getPolyVoltage(channel)};

				inVoltages /= 5.f;

				float algorithmCv = inVoltages[2];

				inVoltages[0] *= knobLevel1;
				inVoltages[1] *= knobLevel2;
				inVoltages[2] += algorithmValue;
				inVoltages[3] += knobTimbre;

				inVoltages = simd::clamp(inVoltages, 0.f, 1.f);

				parameters[channel]->channel_drive[0] = inVoltages[0];
				parameters[channel]->channel_drive[1] = inVoltages[1];

				parameters[channel]->raw_level[0] = parameters[channel]->channel_drive[0];
				parameters[channel]->raw_level[1] = parameters[channel]->channel_drive[1];

				parameters[channel]->modulation_parameter = inVoltages[3];

				if (!bModeSwitchEnabled) {
					parameters[channel]->raw_algorithm_pot = algorithmValue;

					parameters[channel]->raw_algorithm_cv = clamp(algorithmCv, -1.f, 1.f);

					parameters[channel]->modulation_algorithm = inVoltages[2];
					parameters[channel]->raw_algorithm = parameters[channel]->modulation_algorithm;
				}

				parameters[channel]->note =
					60.f * knobLevel1 +
					12.f * inputs[INPUT_LEVEL_1].getNormalPolyVoltage(2.f, channel) + 12.f;
				parameters[channel]->note +=
					log2f(distortiones::kInternalOscillatorSampleRate * args.sampleTime) * 12.f;

				modulators[channel].Process(inputFrames[channel], outputFrames[channel],
											warpiescommon::kBlockSize);
			}

			inputFrames[channel][frames[channel]].l = static_cast<int>(voltagesCarrier[channel]);
			inputFrames[channel][frames[channel]].r = static_cast<int>(voltagesModulator[channel]);

			voltages1x2[channel] = static_cast<float>(outputFrames[channel][frames[channel]].l);
			voltagesAux[channel] = static_cast<float>(outputFrames[channel][frames[channel]].r);
		}

		float_4 workVoltages1;
		float_4 workVoltages2;
		for (int channel = 0; channel < channelCount; channel += 4) {
			workVoltages1 = inputs[INPUT_CARRIER].getPolyVoltageSimd<float_4>(channel);
			workVoltages2 = inputs[INPUT_MODULATOR].getPolyVoltageSimd<float_4>(channel);

			workVoltages1 /= 8.f;
			workVoltages2 /= 8.f;

			workVoltages1 *= 32768.f;
			workVoltages2 *= 32768.f;

			workVoltages1 = simd::clamp(workVoltages1, -32768, 32767);
			workVoltages2 = simd::clamp(workVoltages2, -32768, 32767);

			workVoltages1.store(&voltagesCarrier[channel]);
			workVoltages2.store(&voltagesModulator[channel]);

			workVoltages1 = float_4::load(&voltages1x2[channel]);
			workVoltages2 = float_4::load(&voltagesAux[channel]);

			workVoltages1 /= 32768.f;
			workVoltages2 /= 32768.f;

			workVoltages1 *= 5.f;
			workVoltages2 *= 5.f;

			outputs[OUTPUT_MODULATOR].setVoltageSimd(workVoltages1, channel);
			outputs[OUTPUT_AUX].setVoltageSimd(workVoltages2, channel);
		}

		if (lightsDivider.process()) {
			const float sampleTime = jitteredLightsFrequency * args.sampleTime;

			lights[LIGHT_CARRIER].setBrightness(
				((parameters[0]->carrier_shape == 1) | (parameters[0]->carrier_shape == 2)) *
				kSanguineButtonLightValue);
			lights[LIGHT_CARRIER + 1].setBrightness(
				((parameters[0]->carrier_shape == 2) | (parameters[0]->carrier_shape == 3)) *
				kSanguineButtonLightValue);

			lights[LIGHT_MODE_SWITCH].setBrightness(bModeSwitchEnabled * kSanguineButtonLightValue);

			for (int mode = 0; mode < warpiescommon::kModeCount; ++mode) {
				lights[LIGHT_MODE + mode].setBrightnessSmooth(featureMode == mode, sampleTime);
			}

			if (!bModeSwitchEnabled) {
				float zone;
				const uint8_t (*palette)[3] = featureMode != distortiones::FEATURE_MODE_META
												? warpiespals::paletteFreqsShift
												: warpiespals::paletteDefault;

				zone = 8.f * parameters[0]->modulation_algorithm;
				MAKE_INTEGRAL_FRACTIONAL(zone);
				int integerZoneFractional = static_cast<int>(zone_fractional * 256);

				int aRed = palette[zone_integral][0];
				int bRed = palette[zone_integral + 1][0];

				int aGreen = palette[zone_integral][1];
				int bGreen = palette[zone_integral + 1][1];

				int aBlue = palette[zone_integral][2];
				int bBlue = palette[zone_integral + 1][2];

				float redValue =
					static_cast<float>(aRed + ((bRed - aRed) * integerZoneFractional >> 8)) / 255.f;
				float greenValue =
					static_cast<float>(aGreen + ((bGreen - aGreen) * integerZoneFractional >> 8)) /
					255.f;
				float blueValue =
					static_cast<float>(aBlue + ((bBlue - aBlue) * integerZoneFractional >> 8)) /
					255.f;

				lights[LIGHT_ALGORITHM].setBrightness(redValue);
				lights[LIGHT_ALGORITHM + 1].setBrightness(greenValue);
				lights[LIGHT_ALGORITHM + 2].setBrightness(blueValue);
			} else {
				featureMode = static_cast<distortiones::FeatureMode>(knobAlgorithm);
				modulators[0].set_feature_mode(distortiones::FeatureMode(featureMode));

				long long systemTimeMs = getSystemTimeMs();

				int8_t ramp = systemTimeMs & 127;
				uint8_t tri = (systemTimeMs & 255) < 128 ? 127 + ramp : 255 - ramp;

				lights[LIGHT_ALGORITHM].setBrightnessSmooth(
					((warpiespals::paletteParasiteFeatureMode[featureMode][0] * tri) >> 8) / 255.f,
					sampleTime);
				lights[LIGHT_ALGORITHM + 1].setBrightnessSmooth(
					((warpiespals::paletteParasiteFeatureMode[featureMode][1] * tri) >> 8) / 255.f,
					sampleTime);
				lights[LIGHT_ALGORITHM + 2].setBrightnessSmooth(
					((warpiespals::paletteParasiteFeatureMode[featureMode][2] * tri) >> 8) / 255.f,
					sampleTime);
			}

			for (int channel = 0; channel < channelCount; ++channel) {
				const int currentLight = LIGHT_CHANNEL_MODE + channel * 3;
				distortiones::FeatureMode lightFeatureMode = modulators[channel].feature_mode();

				float_4 rawFeatureMode = {
					static_cast<float>(
						warpiespals::paletteParasiteFeatureMode[lightFeatureMode][0]),
					static_cast<float>(
						warpiespals::paletteParasiteFeatureMode[lightFeatureMode][1]),
					static_cast<float>(
						warpiespals::paletteParasiteFeatureMode[lightFeatureMode][2]),
					0.f};

				rawFeatureMode /= 255.f;

				lights[currentLight].setBrightnessSmooth(rawFeatureMode[0], sampleTime);
				lights[currentLight + 1].setBrightnessSmooth(rawFeatureMode[1], sampleTime);
				lights[currentLight + 2].setBrightnessSmooth(rawFeatureMode[2], sampleTime);
			}

			for (int channel = channelCount; channel < PORT_MAX_CHANNELS; ++channel) {
				const int currentLight = LIGHT_CHANNEL_MODE + channel * 3;
				lights[currentLight].setBrightnessSmooth(0.f, sampleTime);
				lights[currentLight + 1].setBrightnessSmooth(0.f, sampleTime);
				lights[currentLight + 2].setBrightnessSmooth(0.f, sampleTime);
			}
		}
	}

	void onAdd(const AddEvent& e) override {
		jitteredLightsFrequency =
			warpiescommon::kLightsFrequency + (getId() % warpiescommon::kLightsFrequency);
		lightsDivider.setDivision(jitteredLightsFrequency);
	}

	json_t* dataToJson() override {
		json_t* rootJ = SanguineModule::dataToJson();

		setJsonInt(rootJ, "mode", modulators[0].feature_mode());
		setJsonBoolean(rootJ, "NotesModeSelection", bNotesModeSelection);

		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		SanguineModule::dataFromJson(rootJ);

		json_int_t intValue;

		if (getJsonInt(rootJ, "mode", intValue)) {
			modulators[0].set_feature_mode(static_cast<distortiones::FeatureMode>(intValue));
			featureMode = modulators[0].feature_mode();
		}

		getJsonBoolean(rootJ, "NotesModeSelection", bNotesModeSelection);
	}

	void setFeatureMode(int modeNumber) {
		featureMode = modeNumber;
		modulators[0].set_feature_mode(distortiones::FeatureMode(featureMode));
	}
};

static const std::vector<std::string> distortionesModelLabels = {
	"Binaural doppler panner",
	"Wave folder",
	"Chebyschev wave shaper",
	"Frequency shifter",
	"Dual bit mangler",
	"Comparator with Chebyschev waveshaper",
	"Vocoder",
	"Variable-rate delay",
	"Meta mode",
};

struct DistortionesWidget : SanguineModuleWidget {
	explicit DistortionesWidget(Distortiones* module) {
		setModule(module);

		moduleName = "distortiones";
		panelSize = sanguineThemes::SIZE_10;
		backplateColor = sanguineThemes::PLATE_RED;

		makePanel();

		addScrews(SCREW_ALL);

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<RedLight>>>(
			millimetersToPixelsVec(45.963, 12.897), module, Distortiones::PARAM_MODE_SWITCH,
			Distortiones::LIGHT_MODE_SWITCH));

		addParam(createParamCentered<Rogan6PSWhite>(millimetersToPixelsVec(25.4, 37.486), module,
													Distortiones::PARAM_ALGORITHM));
		addChild(createLightCentered<Rogan6PSLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(25.4, 37.486), module, Distortiones::LIGHT_ALGORITHM));

		addInput(createInputCentered<BananutBlackPoly>(millimetersToPixelsVec(8.412, 63.862),
													   module, Distortiones::INPUT_MODE));

		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<GreenRedLight>>>(
			millimetersToPixelsVec(25.4, 63.862), module, Distortiones::PARAM_CARRIER,
			Distortiones::LIGHT_CARRIER));

		addInput(createInputCentered<BananutPurplePoly>(millimetersToPixelsVec(42.388, 63.862),
														module, Distortiones::INPUT_ALGORITHM));

		addParam(createParamCentered<Sanguine1PYellow>(millimetersToPixelsVec(8.412, 79.451),
													   module, Distortiones::PARAM_LEVEL_1));
		addParam(createParamCentered<Sanguine1PBlue>(millimetersToPixelsVec(25.4, 79.451), module,
													 Distortiones::PARAM_LEVEL_2));
		addParam(createParamCentered<Rogan1PWhite>(millimetersToPixelsVec(42.388, 79.669), module,
												   Distortiones::PARAM_TIMBRE));

		addInput(createInputCentered<BananutYellowPoly>(millimetersToPixelsVec(8.412, 96.146),
														module, Distortiones::INPUT_LEVEL_1));
		addInput(createInputCentered<BananutBluePoly>(millimetersToPixelsVec(25.4, 96.146), module,
													  Distortiones::INPUT_LEVEL_2));
		addInput(createInputCentered<BananutPurplePoly>(millimetersToPixelsVec(42.388, 96.146),
														module, Distortiones::INPUT_TIMBRE));

		addInput(createInputCentered<BananutGreenPoly>(millimetersToPixelsVec(7.925, 112.172),
													   module, Distortiones::INPUT_CARRIER));
		addInput(createInputCentered<BananutGreenPoly>(millimetersToPixelsVec(18.777, 112.172),
													   module, Distortiones::INPUT_MODULATOR));
		addOutput(createOutputCentered<BananutRedPoly>(millimetersToPixelsVec(32.044, 112.172),
													   module, Distortiones::OUTPUT_MODULATOR));
		addOutput(createOutputCentered<BananutRedPoly>(millimetersToPixelsVec(42.896, 112.172),
													   module, Distortiones::OUTPUT_AUX));

		addChild(createLightCentered<TinyLight<GreenLight>>(millimetersToPixelsVec(13.849, 58.44),
															module, Distortiones::LIGHT_MODE));
		addChild(createLightCentered<TinyLight<GreenLight>>(millimetersToPixelsVec(3.776, 47.107),
															module, Distortiones::LIGHT_MODE + 1));
		addChild(createLightCentered<TinyLight<GreenLight>>(millimetersToPixelsVec(2.716, 31.98),
															module, Distortiones::LIGHT_MODE + 2));
		addChild(createLightCentered<TinyLight<GreenLight>>(millimetersToPixelsVec(11.122, 19.359),
															module, Distortiones::LIGHT_MODE + 3));
		addChild(createLightCentered<TinyLight<GreenLight>>(millimetersToPixelsVec(25.482, 14.496),
															module, Distortiones::LIGHT_MODE + 4));
		addChild(createLightCentered<TinyLight<GreenLight>>(millimetersToPixelsVec(39.824, 19.413),
															module, Distortiones::LIGHT_MODE + 5));
		addChild(createLightCentered<TinyLight<GreenLight>>(millimetersToPixelsVec(48.183, 32.064),
															module, Distortiones::LIGHT_MODE + 6));
		addChild(createLightCentered<TinyLight<GreenLight>>(millimetersToPixelsVec(47.067, 47.187),
															module, Distortiones::LIGHT_MODE + 7));
		addChild(createLightCentered<TinyLight<GreenLight>>(millimetersToPixelsVec(36.952, 58.483),
															module, Distortiones::LIGHT_MODE + 8));

		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(14.281, 62.532), module, Distortiones::LIGHT_CHANNEL_MODE));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(16.398, 62.532), module,
			Distortiones::LIGHT_CHANNEL_MODE + 1 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(18.516, 62.532), module,
			Distortiones::LIGHT_CHANNEL_MODE + 2 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(20.633, 62.532), module,
			Distortiones::LIGHT_CHANNEL_MODE + 3 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(30.148, 62.532), module,
			Distortiones::LIGHT_CHANNEL_MODE + 4 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(32.265, 62.532), module,
			Distortiones::LIGHT_CHANNEL_MODE + 5 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(34.382, 62.532), module,
			Distortiones::LIGHT_CHANNEL_MODE + 6 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(36.5, 62.532), module,
			Distortiones::LIGHT_CHANNEL_MODE + 7 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(14.281, 65.191), module,
			Distortiones::LIGHT_CHANNEL_MODE + 8 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(16.398, 65.191), module,
			Distortiones::LIGHT_CHANNEL_MODE + 9 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(18.516, 65.191), module,
			Distortiones::LIGHT_CHANNEL_MODE + 10 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(20.633, 65.191), module,
			Distortiones::LIGHT_CHANNEL_MODE + 11 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(30.148, 65.191), module,
			Distortiones::LIGHT_CHANNEL_MODE + 12 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(32.265, 65.191), module,
			Distortiones::LIGHT_CHANNEL_MODE + 13 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(34.382, 65.191), module,
			Distortiones::LIGHT_CHANNEL_MODE + 14 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(36.5, 65.191), module,
			Distortiones::LIGHT_CHANNEL_MODE + 15 * 3));
	}

	void appendContextMenu(Menu* menu) override {
		SanguineModuleWidget::appendContextMenu(menu);

		Distortiones* module = dynamic_cast<Distortiones*>(this->module);

		menu->addChild(new MenuSeparator);

		menu->addChild(createIndexSubmenuItem(
			"Mode", distortionesModelLabels, [=]() { return module->featureMode; },
			[=](int i) { module->setFeatureMode(i); }));

		menu->addChild(new MenuSeparator);

		menu->addChild(createBoolPtrMenuItem("C4-G#4 direct mode selection", "",
											 &module->bNotesModeSelection));
	}
};

Model* modelDistortiones = createModel<Distortiones, DistortionesWidget>("Sanguine-Distortiones");