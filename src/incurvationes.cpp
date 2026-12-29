#include "plugin.hpp"
#include "sanguinecomponents.hpp"
#include "sanguinehelpers.hpp"

#include "warps/dsp/modulator.h"

#include "warpiescommon.hpp"
#include "warpiespals.hpp"

#pragma GCC diagnostic ignored "-Wclass-memaccess"

using namespace sanguineCommonCode;

struct Incurvationes : SanguineModule {
	enum ParamIds {
		PARAM_ALGORITHM,
		PARAM_TIMBRE,
		PARAM_CARRIER,
		PARAM_LEVEL_1,
		PARAM_LEVEL_2,
		PARAM_EASTER_EGG,
		PARAMS_COUNT
	};
	enum InputIds {
		INPUT_LEVEL_1,
		INPUT_LEVEL_2,
		INPUT_ALGORITHM,
		INPUT_TIMBRE,
		INPUT_CARRIER,
		INPUT_MODULATOR,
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
		LIGHT_EASTER_EGG,
		ENUMS(LIGHT_CHANNEL_ALGORITHM, PORT_MAX_CHANNELS * 3),
		LIGHTS_COUNT
	};


	int frames[PORT_MAX_CHANNELS] = {};
	int jitteredLightsFrequency;

	sanguinewarps::Modulator modulators[PORT_MAX_CHANNELS];
	sanguinewarps::ShortFrame inputFrames[PORT_MAX_CHANNELS][warpiescommon::kBlockSize] = {};
	sanguinewarps::ShortFrame outputFrames[PORT_MAX_CHANNELS][warpiescommon::kBlockSize] = {};

	bool bEasterEggEnabled = false;

	dsp::ClockDivider lightsDivider;

	sanguinewarps::Parameters* parameters[PORT_MAX_CHANNELS];

	float colorValues[PORT_MAX_CHANNELS][3] = {};
	float voltagesCarrier[PORT_MAX_CHANNELS] = {};
	float voltagesModulator[PORT_MAX_CHANNELS] = {};
	float voltages1x2[PORT_MAX_CHANNELS] = {};
	float voltagesAux[PORT_MAX_CHANNELS] = {};

	Incurvationes() {
		config(PARAMS_COUNT, INPUTS_COUNT, OUTPUTS_COUNT, LIGHTS_COUNT);

		configButton(PARAM_EASTER_EGG, "Frequency shifter (Easter egg)");

		configParam(PARAM_ALGORITHM, 0.f, 8.f, 0.f, "Algorithm");

		configParam(PARAM_CARRIER, 0.f, 3.f, 0.f, "Internal oscillator mode");

		configParam(PARAM_TIMBRE, 0.f, 1.f, 0.5f, "Timbre", "%", 0.f, 100.f);

		configParam(PARAM_LEVEL_1, 0.f, 1.f, 0.65f,
					"External oscillator amplitude / internal oscillator frequency", "%", 0.f,
					100.f);
		configParam(PARAM_LEVEL_2, 0.f, 1.f, 0.65f, "Modulator amplitude", "%", 0.f, 100.f);

		configInput(INPUT_LEVEL_1, "Level 1");
		configInput(INPUT_LEVEL_2, "Level 2");
		configInput(INPUT_ALGORITHM, "Algorithm");
		configInput(INPUT_TIMBRE, "Timbre");
		configInput(INPUT_CARRIER, "Carrier");
		configInput(INPUT_MODULATOR, "Modulator");

		configOutput(OUTPUT_MODULATOR, "Modulator");
		configOutput(OUTPUT_AUX, "Auxiliary");

		configBypass(INPUT_MODULATOR, OUTPUT_MODULATOR);

		for (int channel = 0; channel < PORT_MAX_CHANNELS; ++channel) {
			memset(static_cast<void*>(&modulators[channel]), 0, sizeof(sanguinewarps::Modulator));
			modulators[channel].Init(sanguinewarps::kInternalOscillatorSampleRate);
			parameters[channel] = modulators[channel].mutable_parameters();
		}
	}

	void process(const ProcessArgs& args) override {
		using simd::float_4;

		int channelCount = std::max(
			std::max(inputs[INPUT_CARRIER].getChannels(), inputs[INPUT_MODULATOR].getChannels()),
			1);

		outputs[OUTPUT_MODULATOR].setChannels(channelCount);
		outputs[OUTPUT_AUX].setChannels(channelCount);

		int32_t internalOscillator = static_cast<int32_t>(params[PARAM_CARRIER].getValue());

		bEasterEggEnabled = static_cast<bool>(params[PARAM_EASTER_EGG].getValue());

		float algorithmValue = params[PARAM_ALGORITHM].getValue() / 8.f;

		float knobLevel1 = params[PARAM_LEVEL_1].getValue();
		float knobLevel2 = params[PARAM_LEVEL_2].getValue();

		float knobTimbre = params[PARAM_TIMBRE].getValue();

		for (int channel = 0; channel < channelCount; ++channel) {
			parameters[channel]->carrier_shape = internalOscillator;

			modulators[channel].set_easter_egg(bEasterEggEnabled);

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

				parameters[channel]->frequency_shift_cv = clamp(inVoltages[2], -1.f, 1.f);

				inVoltages[0] *= knobLevel1;
				inVoltages[1] *= knobLevel2;
				inVoltages[2] += algorithmValue;
				inVoltages[3] += knobTimbre;

				inVoltages = simd::clamp(inVoltages, 0.f, 1.f);

				parameters[channel]->channel_drive[0] = inVoltages[0];
				parameters[channel]->channel_drive[1] = inVoltages[1];

				parameters[channel]->modulation_algorithm = inVoltages[2];

				parameters[channel]->modulation_parameter = inVoltages[3];

				parameters[channel]->frequency_shift_pot = algorithmValue;
				parameters[channel]->phase_shift = parameters[channel]->modulation_algorithm;

				parameters[channel]->note =
					60.f * knobLevel1 +
					12.f * inputs[INPUT_LEVEL_1].getNormalPolyVoltage(2.f, channel) + 12.f;
				parameters[channel]->note +=
					log2f(sanguinewarps::kInternalOscillatorSampleRate * args.sampleTime) * 12.f;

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
			lights[LIGHT_CARRIER].setBrightness(
				((parameters[0]->carrier_shape == 1) | (parameters[0]->carrier_shape == 2)) *
				kSanguineButtonLightValue);
			lights[LIGHT_CARRIER + 1].setBrightness(
				((parameters[0]->carrier_shape == 2) | (parameters[0]->carrier_shape == 3)) *
				kSanguineButtonLightValue);

			lights[LIGHT_EASTER_EGG].setBrightness(bEasterEggEnabled * kSanguineButtonLightValue);

			const uint8_t (*palette)[3];

			palette =
				bEasterEggEnabled ? warpiespals::paletteFreqsShift : warpiespals::paletteDefault;

			for (int channel = 0; channel < channelCount; ++channel) {
				const int currentLight = LIGHT_CHANNEL_ALGORITHM + channel * 3;

				float zone = 8.f * (bEasterEggEnabled ? parameters[channel]->phase_shift
													  : parameters[channel]->modulation_algorithm);

				MAKE_INTEGRAL_FRACTIONAL(zone);
				int integerZoneFractional = static_cast<int>(zone_fractional * 256);

				int aRed = palette[zone_integral][0];
				int bRed = palette[zone_integral + 1][0];

				int aGreen = palette[zone_integral][1];
				int bGreen = palette[zone_integral + 1][1];

				int aBlue = palette[zone_integral][2];
				int bBlue = palette[zone_integral + 1][2];

				colorValues[channel][0] =
					static_cast<float>(aRed + ((bRed - aRed) * integerZoneFractional >> 8));
				colorValues[channel][1] =
					static_cast<float>(aGreen + ((bGreen - aGreen) * integerZoneFractional >> 8));
				colorValues[channel][2] =
					static_cast<float>(aBlue + ((bBlue - aBlue) * integerZoneFractional >> 8));

				colorValues[channel][0] /= 255.f;
				colorValues[channel][1] /= 255.f;
				colorValues[channel][2] /= 255.f;

				lights[currentLight].setBrightness(colorValues[channel][0]);
				lights[currentLight + 1].setBrightness(colorValues[channel][1]);
				lights[currentLight + 2].setBrightness(colorValues[channel][2]);
			}

			for (int channel = channelCount; channel < PORT_MAX_CHANNELS; ++channel) {
				const int currentLight = LIGHT_CHANNEL_ALGORITHM + channel * 3;

				lights[currentLight].setBrightness(0.f);
				lights[currentLight + 1].setBrightness(0.f);
				lights[currentLight + 2].setBrightness(0.f);
			}

			lights[LIGHT_ALGORITHM].setBrightness(colorValues[0][0]);
			lights[LIGHT_ALGORITHM + 1].setBrightness(colorValues[0][1]);
			lights[LIGHT_ALGORITHM + 2].setBrightness(colorValues[0][2]);
		}
	}

	void onAdd(const AddEvent& e) override {
		jitteredLightsFrequency =
			warpiescommon::kLightsFrequency + (getId() % warpiescommon::kLightsFrequency);
		lightsDivider.setDivision(jitteredLightsFrequency);
	}
};

struct IncurvationesWidget : SanguineModuleWidget {
	explicit IncurvationesWidget(Incurvationes* module) {
		setModule(module);

		moduleName = "incurvationes";
		panelSize = sanguineThemes::SIZE_10;
		backplateColor = sanguineThemes::PLATE_PURPLE;

		makePanel();

		addScrews(SCREW_ALL);

		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<RedLight>>>(
			millimetersToPixelsVec(45.963, 12.897), module, Incurvationes::PARAM_EASTER_EGG,
			Incurvationes::LIGHT_EASTER_EGG));

		addParam(createParamCentered<Rogan6PSWhite>(millimetersToPixelsVec(25.4, 37.486), module,
													Incurvationes::PARAM_ALGORITHM));
		addChild(createLightCentered<Rogan6PSLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(25.4, 37.486), module, Incurvationes::LIGHT_ALGORITHM));
		addParam(createParamCentered<Rogan1PWhite>(millimetersToPixelsVec(42.388, 79.669), module,
												   Incurvationes::PARAM_TIMBRE));
		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<GreenRedLight>>>(
			millimetersToPixelsVec(25.4, 63.862), module, Incurvationes::PARAM_CARRIER,
			Incurvationes::LIGHT_CARRIER));

		addInput(createInputCentered<BananutPurplePoly>(millimetersToPixelsVec(42.388, 63.862),
														module, Incurvationes::INPUT_ALGORITHM));

		addParam(createParamCentered<Sanguine1PYellow>(millimetersToPixelsVec(8.412, 79.451),
													   module, Incurvationes::PARAM_LEVEL_1));
		addParam(createParamCentered<Sanguine1PBlue>(millimetersToPixelsVec(25.4, 79.451), module,
													 Incurvationes::PARAM_LEVEL_2));

		addInput(createInputCentered<BananutYellowPoly>(millimetersToPixelsVec(8.412, 96.146),
														module, Incurvationes::INPUT_LEVEL_1));
		addInput(createInputCentered<BananutBluePoly>(millimetersToPixelsVec(25.4, 96.146), module,
													  Incurvationes::INPUT_LEVEL_2));
		addInput(createInputCentered<BananutPurplePoly>(millimetersToPixelsVec(42.388, 96.146),
														module, Incurvationes::INPUT_TIMBRE));

		addInput(createInputCentered<BananutGreenPoly>(millimetersToPixelsVec(7.925, 112.172),
													   module, Incurvationes::INPUT_CARRIER));
		addInput(createInputCentered<BananutGreenPoly>(millimetersToPixelsVec(18.777, 112.172),
													   module, Incurvationes::INPUT_MODULATOR));
		addOutput(createOutputCentered<BananutRedPoly>(millimetersToPixelsVec(32.044, 112.172),
													   module, Incurvationes::OUTPUT_MODULATOR));
		addOutput(createOutputCentered<BananutRedPoly>(millimetersToPixelsVec(42.896, 112.172),
													   module, Incurvationes::OUTPUT_AUX));

		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(14.281, 62.532), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(16.398, 62.532), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 1 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(18.516, 62.532), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 2 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(20.633, 62.532), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 3 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(30.148, 62.532), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 4 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(32.265, 62.532), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 5 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(34.382, 62.532), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 6 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(36.5, 62.532), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 7 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(14.281, 65.191), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 8 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(16.398, 65.191), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 9 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(18.516, 65.191), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 10 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(20.633, 65.191), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 11 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(30.148, 65.191), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 12 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(32.265, 65.191), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 13 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(34.382, 65.191), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 14 * 3));
		addChild(createLightCentered<TinyLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(36.5, 65.191), module,
			Incurvationes::LIGHT_CHANNEL_ALGORITHM + 15 * 3));
	}
};

Model* modelIncurvationes =
	createModel<Incurvationes, IncurvationesWidget>("Sanguine-Incurvationes");
