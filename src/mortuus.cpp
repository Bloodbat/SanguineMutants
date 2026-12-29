#include "plugin.hpp"
#include "sanguinecomponents.hpp"
#include "sanguinehelpers.hpp"
#include "sanguinejson.hpp"

#include "deadman/deadman_processors.h"

#include "mortuus.hpp"
#ifndef METAMODULE
#include "ansa.hpp"
#endif

#pragma GCC diagnostic ignored "-Wclass-memaccess"

/* TODO: MetaModule has no expander support at the moment, if it is ever implemented,
   restore expander code! (helpfully surrounded by ifdefs/ifndefs) */

struct Mortuus : SanguineModule {
	enum ParamIds {
		PARAM_KNOB_1,
		PARAM_KNOB_2,
		PARAM_KNOB_3,
		PARAM_KNOB_4,
		PARAM_EDIT_MODE,
		PARAM_EXPERT_MODE,
		PARAM_CHANNEL_SELECT,
		PARAM_TRIGGER_1,
		PARAM_TRIGGER_2,
		PARAM_MODE,
		PARAMS_COUNT
	};
	enum InputIds {
		INPUT_GATE_1,
		INPUT_GATE_2,
		INPUTS_COUNT
	};
	enum OutputIds {
		OUTPUT_OUT_1,
		OUTPUT_OUT_2,
		OUTPUTS_COUNT
	};
	enum LightIds {
		LIGHT_TRIGGER_1,
		LIGHT_TRIGGER_2,
		LIGHT_CHANNEL_1,
		LIGHT_CHANNEL_2,
		ENUMS(LIGHT_CHANNEL_SELECT, apicesCommon::kChannelCount),
		LIGHT_SPLIT_MODE,
		LIGHT_EXPERT_MODE,
		ENUMS(LIGHT_KNOBS_MODE, apicesCommon::kKnobCount * 3),
		LIGHT_FUNCTION_1,
		LIGHT_FUNCTION_2,
		LIGHT_FUNCTION_3,
		LIGHT_FUNCTION_4,
#ifndef METAMODULE
		LIGHT_EXPANDER,
#endif
		LIGHTS_COUNT
	};

	apicesCommon::EditModes editMode = apicesCommon::EDIT_MODE_TWIN;
	apicesCommon::EditModes lastEditMode = apicesCommon::EDIT_MODE_LAST;
	mortuus::ProcessorFunctions processorFunctions[apicesCommon::kChannelCount] = {
		mortuus::FUNCTION_ENVELOPE, mortuus::FUNCTION_ENVELOPE};
	mortuus::ProcessorFunctions lastProcessorFunctions[apicesCommon::kChannelCount] = {
		mortuus::FUNCTION_LAST, mortuus::FUNCTION_LAST};
	apicesCommon::Settings settings = {};

	uint8_t potValues[apicesCommon::kPotCount] = {};

	bool bSnapMode = false;
	bool snapped[apicesCommon::kKnobCount] = {};

#ifndef METAMODULE
	bool bExpanderConnected = false;
	bool bHadExpander = false;
#endif

	// Update descriptions/oleds every 16 samples.
	static const int kLightsFrequency = 16;
	int jitteredLightsFrequency;

	int32_t adcLp[apicesCommon::kAdcChannelCount] = {};
	int32_t adcValue[apicesCommon::kAdcChannelCount] = {};
	int32_t adcThreshold[apicesCommon::kAdcChannelCount] = {};

	deadman::Processors processors[apicesCommon::kChannelCount];

	int16_t output[apicesCommon::kBlockSize] = {};
	int16_t lightsBrightness[apicesCommon::kChannelCount] = {};

	dsp::SchmittTrigger stSwitches[apicesCommon::kButtonCount];

	dsp::ClockDivider lightsDivider;

	deadman::GateFlags gateFlags[apicesCommon::kChannelCount] = {};

	dsp::SampleRateConverter<apicesCommon::kChannelCount> srcOutput;
	dsp::DoubleRingBuffer<dsp::Frame<apicesCommon::kChannelCount>, 256> drbOutputBuffer;

	struct Block {
		deadman::GateFlags input[apicesCommon::kChannelCount][apicesCommon::kBlockSize] = {};
		uint16_t output[apicesCommon::kChannelCount][apicesCommon::kBlockSize] = {};
	};

	struct Slice {
		Block* block;
		size_t frame_index;
	};

	Block block[apicesCommon::kBlockCount] = {};
	size_t ioFrame = 0;
	size_t ioBlock = 0;
	size_t renderBlock = apicesCommon::kBlockCount / 2;

#ifndef METAMODULE
	Ansa* ansaExpander = nullptr;
#endif

	std::string displayText1 = "";
	std::string displayText2 = "";

#ifndef METAMODULE
	std::string oledText1 = "";
	std::string oledText2 = "";
	std::string oledText3 = "";
	std::string oledText4 = "";
#endif

	const deadman::ProcessorFunction
		processorFunctionTable[mortuus::FUNCTION_LAST][apicesCommon::kChannelCount] = {
			{deadman::PROCESSOR_FUNCTION_ENVELOPE,                  deadman::PROCESSOR_FUNCTION_ENVELOPE     },
			{deadman::PROCESSOR_FUNCTION_LFO,                       deadman::PROCESSOR_FUNCTION_LFO          },
			{deadman::PROCESSOR_FUNCTION_TAP_LFO,                   deadman::PROCESSOR_FUNCTION_TAP_LFO      },
			{deadman::PROCESSOR_FUNCTION_BASS_DRUM,                 deadman::PROCESSOR_FUNCTION_SNARE_DRUM   },
			{deadman::PROCESSOR_FUNCTION_DUAL_ATTACK_ENVELOPE,
			 deadman::PROCESSOR_FUNCTION_DUAL_ATTACK_ENVELOPE                                                },
			{deadman::PROCESSOR_FUNCTION_REPEATING_ATTACK_ENVELOPE,
			 deadman::PROCESSOR_FUNCTION_REPEATING_ATTACK_ENVELOPE                                           },
			{deadman::PROCESSOR_FUNCTION_LOOPING_ENVELOPE,
			 deadman::PROCESSOR_FUNCTION_LOOPING_ENVELOPE                                                    },
			{deadman::PROCESSOR_FUNCTION_RANDOMISED_ENVELOPE,
			 deadman::PROCESSOR_FUNCTION_RANDOMISED_ENVELOPE                                                 },
			{deadman::PROCESSOR_FUNCTION_BOUNCING_BALL,             deadman::PROCESSOR_FUNCTION_BOUNCING_BALL},
			{deadman::PROCESSOR_FUNCTION_FMLFO,                     deadman::PROCESSOR_FUNCTION_FMLFO        },
			{deadman::PROCESSOR_FUNCTION_RFMLFO,                    deadman::PROCESSOR_FUNCTION_RFMLFO       },
			{deadman::PROCESSOR_FUNCTION_WSMLFO,                    deadman::PROCESSOR_FUNCTION_WSMLFO       },
			{deadman::PROCESSOR_FUNCTION_RWSMLFO,                   deadman::PROCESSOR_FUNCTION_RWSMLFO      },
			{deadman::PROCESSOR_FUNCTION_PLO,                       deadman::PROCESSOR_FUNCTION_PLO          },
			{deadman::PROCESSOR_FUNCTION_MINI_SEQUENCER,
			 deadman::PROCESSOR_FUNCTION_MINI_SEQUENCER                                                      },
			{deadman::PROCESSOR_FUNCTION_MOD_SEQUENCER,             deadman::PROCESSOR_FUNCTION_MOD_SEQUENCER},
			{deadman::PROCESSOR_FUNCTION_PULSE_SHAPER,              deadman::PROCESSOR_FUNCTION_PULSE_SHAPER },
			{deadman::PROCESSOR_FUNCTION_PULSE_RANDOMIZER,
			 deadman::PROCESSOR_FUNCTION_PULSE_RANDOMIZER                                                    },
			{deadman::PROCESSOR_FUNCTION_TURING_MACHINE,
			 deadman::PROCESSOR_FUNCTION_TURING_MACHINE                                                      },
			{deadman::PROCESSOR_FUNCTION_BYTEBEATS,                 deadman::PROCESSOR_FUNCTION_BYTEBEATS    },
			{deadman::PROCESSOR_FUNCTION_FM_DRUM,                   deadman::PROCESSOR_FUNCTION_FM_DRUM      },
			{deadman::PROCESSOR_FUNCTION_CYMBAL,                    deadman::PROCESSOR_FUNCTION_CYMBAL       },
			{deadman::PROCESSOR_FUNCTION_RANDOMISED_BASS_DRUM,
			 deadman::PROCESSOR_FUNCTION_RANDOMISED_SNARE_DRUM                                               },
			{deadman::PROCESSOR_FUNCTION_HIGH_HAT,                  deadman::PROCESSOR_FUNCTION_HIGH_HAT     },
			{deadman::PROCESSOR_FUNCTION_NUMBER_STATION,
			 deadman::PROCESSOR_FUNCTION_NUMBER_STATION                                                      }
    };

	Mortuus() {
		config(PARAMS_COUNT, INPUTS_COUNT, OUTPUTS_COUNT, LIGHTS_COUNT);

		configSwitch(
			PARAM_MODE, 0.f, mortuus::FUNCTION_LAST - 1, 0.f, "Mode", mortuus::modeKnobLabels);

		configParam(PARAM_KNOB_1, 0.f, 65535.f, 32678.f, "Knob 1", "%", 0.f, (1.f / 65535.f) * 100);
		configParam(PARAM_KNOB_2, 0.f, 65535.f, 32678.f, "Knob 2", "%", 0.f, (1.f / 65535.f) * 100);
		configParam(PARAM_KNOB_3, 0.f, 65535.f, 32678.f, "Knob 3", "%", 0.f, (1.f / 65535.f) * 100);
		configParam(PARAM_KNOB_4, 0.f, 65535.f, 32678.f, "Knob 4", "%", 0.f, (1.f / 65535.f) * 100);
		configButton(PARAM_EDIT_MODE, "Toggle split mode");
		configButton(PARAM_CHANNEL_SELECT, "Expert mode channel select");
		configButton(PARAM_EXPERT_MODE, "Toggle expert mode");
		configButton(PARAM_TRIGGER_1, "Trigger 1");
		configButton(PARAM_TRIGGER_2, "Trigger 2");

		settings.editMode = apicesCommon::EDIT_MODE_TWIN;
		settings.processorFunctions[0] = mortuus::FUNCTION_ENVELOPE;
		settings.processorFunctions[1] = mortuus::FUNCTION_ENVELOPE;
		settings.snapMode = false;

		for (size_t channel = 0; channel < apicesCommon::kChannelCount; ++channel) {
			memset(static_cast<void*>(&processors[channel]), 0, sizeof(deadman::Processors));
			processors[channel].Init(channel);
		}

		init();
	}

	void process(const ProcessArgs& args) override {
		float sampleTime = 0.f;

		bool bIsLightsTurn = lightsDivider.process();

#ifndef METAMODULE
		bool bExpanderAvailable = bExpanderConnected && !(ansaExpander->isBypassed());
#endif

		// Update knobs / lights every 16 samples only.
		if (bIsLightsTurn) {
			// For refreshLeds(): it is only updated every n samples, for proper light smoothing.
			sampleTime = args.sampleTime * jitteredLightsFrequency;

			pollSwitches(args, sampleTime);
			pollPots();
			updateOleds();

#ifndef METAMODULE
			lights[LIGHT_EXPANDER].setBrightnessSmooth(
				bExpanderAvailable * kSanguineButtonLightValue, sampleTime);
#endif
		}

		mortuus::ProcessorFunctions currentFunction = getProcessorFunction();
		if (params[PARAM_MODE].getValue() != currentFunction) {
			currentFunction =
				static_cast<mortuus::ProcessorFunctions>(params[PARAM_MODE].getValue());
			setFunction(editMode - apicesCommon::EDIT_MODE_FIRST, currentFunction);
			saveState();
		}

#ifndef METAMODULE
		if (bExpanderConnected) {
			bHadExpander = true;

			if (bExpanderAvailable) {
				// Channel 1 strip.
				simd::float_4 expanderCVValues1 = {
					ansaExpander->getInput(Ansa::INPUT_PARAM_CV_1).getVoltage(),
					ansaExpander->getInput(Ansa::INPUT_PARAM_CV_2).getVoltage(),
					ansaExpander->getInput(Ansa::INPUT_PARAM_CV_3).getVoltage(),
					ansaExpander->getInput(Ansa::INPUT_PARAM_CV_4).getVoltage()};

				simd::float_4 expanderKnobValues1 = {
					ansaExpander->getParam(Ansa::PARAM_PARAM_CV_1).getValue(),
					ansaExpander->getParam(Ansa::PARAM_PARAM_CV_2).getValue(),
					ansaExpander->getParam(Ansa::PARAM_PARAM_CV_3).getValue(),
					ansaExpander->getParam(Ansa::PARAM_PARAM_CV_4).getValue()};

				expanderCVValues1 /= 5.f;
				expanderCVValues1 = clamp(expanderCVValues1, -1.f, 1.f);
				expanderCVValues1 *= 255.f;

				expanderCVValues1 *= expanderKnobValues1;

				simd::int32_4 moduleKnobValues1 = {
					potValues[0], potValues[1], potValues[2], potValues[3]};
				simd::int32_4 expanderModulatedValues1 = expanderCVValues1;

				expanderModulatedValues1 += moduleKnobValues1;

				expanderModulatedValues1 = expanderModulatedValues1 << 8;

				expanderModulatedValues1 = clamp(expanderModulatedValues1, 0, 65535);

				// Channel 2 strip.
				simd::int32_4 expanderModulatedValues2;

				if (editMode > apicesCommon::EDIT_MODE_SPLIT) {
					simd::float_4 expanderCVValues2 = {
						ansaExpander->getInput(Ansa::INPUT_PARAM_CV_CHANNEL_2_1).getVoltage(),
						ansaExpander->getInput(Ansa::INPUT_PARAM_CV_CHANNEL_2_2).getVoltage(),
						ansaExpander->getInput(Ansa::INPUT_PARAM_CV_CHANNEL_2_3).getVoltage(),
						ansaExpander->getInput(Ansa::INPUT_PARAM_CV_CHANNEL_2_4).getVoltage()};

					simd::float_4 expanderKnobValues2 = {
						ansaExpander->getParam(Ansa::PARAM_PARAM_CV_CHANNEL_2_1).getValue(),
						ansaExpander->getParam(Ansa::PARAM_PARAM_CV_CHANNEL_2_2).getValue(),
						ansaExpander->getParam(Ansa::PARAM_PARAM_CV_CHANNEL_2_3).getValue(),
						ansaExpander->getParam(Ansa::PARAM_PARAM_CV_CHANNEL_2_4).getValue()};

					expanderCVValues2 /= 5.f;
					expanderCVValues2 = clamp(expanderCVValues2, -1.f, 1.f);
					expanderCVValues2 *= 255.f;

					expanderCVValues2 *= expanderKnobValues2;

					simd::int32_4 moduleKnobValues2 = {
						potValues[4], potValues[5], potValues[6], potValues[7]};

					expanderModulatedValues2 = expanderCVValues2;

					expanderModulatedValues2 += moduleKnobValues2;

					expanderModulatedValues2 = expanderModulatedValues2 << 8;

					expanderModulatedValues2 = clamp(expanderModulatedValues2, 0, 65535);
				}

				int lightParamRed;
				int currentLightGreen;
				int currentLightBlue;

				size_t knob;

				switch (editMode) {
				case apicesCommon::EDIT_MODE_TWIN:
					for (knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
						processors[0].set_parameter(knob, expanderModulatedValues1[knob]);
						processors[1].set_parameter(knob, expanderModulatedValues1[knob]);
					}
					if (bIsLightsTurn) {
						ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1)
							.setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
						ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1 + 1)
							.setBrightnessSmooth(0.f, sampleTime);
						ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1 + 2)
							.setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);

						for (knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
							lightParamRed = Ansa::LIGHT_PARAM_1 + knob * 3;
							currentLightGreen = lightParamRed + 1;
							currentLightBlue = lightParamRed + 2;

							ansaExpander->getLight(lightParamRed)
								.setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
							ansaExpander->getLight(currentLightGreen)
								.setBrightnessSmooth(0.f, sampleTime);
							ansaExpander->getLight(currentLightBlue)
								.setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
						}

						switchExpanderChannel2Lights(false, sampleTime);
					}
					break;

				case apicesCommon::EDIT_MODE_SPLIT:
					for (knob = 0; knob < 2; ++knob) {
						processors[0].set_parameter(knob, expanderModulatedValues1[knob]);
					}
					for (knob = 2; knob < apicesCommon::kKnobCount; ++knob) {
						processors[1].set_parameter(knob - 2, expanderModulatedValues1[knob]);
					}

					if (bIsLightsTurn) {
						ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1)
							.setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
						ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1 + 1)
							.setBrightnessSmooth(0.f, sampleTime);
						ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1 + 2)
							.setBrightnessSmooth(0.f, sampleTime);

						for (size_t knob = 0; knob < 2; ++knob) {
							lightParamRed = Ansa::LIGHT_PARAM_1 + knob * 3;
							currentLightGreen = lightParamRed + 1;
							currentLightBlue = lightParamRed + 2;

							ansaExpander->getLight(lightParamRed)
								.setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
							ansaExpander->getLight(currentLightGreen)
								.setBrightnessSmooth(0.f, sampleTime);
							ansaExpander->getLight(currentLightBlue)
								.setBrightnessSmooth(0.f, sampleTime);
						}

						for (size_t knob = 2; knob < apicesCommon::kKnobCount; ++knob) {
							lightParamRed = Ansa::LIGHT_PARAM_1 + knob * 3;
							currentLightGreen = lightParamRed + 1;
							currentLightBlue = lightParamRed + 2;

							ansaExpander->getLight(lightParamRed)
								.setBrightnessSmooth(0.f, sampleTime);
							ansaExpander->getLight(currentLightGreen)
								.setBrightnessSmooth(0.f, sampleTime);
							ansaExpander->getLight(currentLightBlue)
								.setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
						}

						switchExpanderChannel2Lights(false, sampleTime);
					}
					break;

				case apicesCommon::EDIT_MODE_FIRST:
				case apicesCommon::EDIT_MODE_SECOND:
					for (knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
						processors[0].set_parameter(knob, expanderModulatedValues1[knob]);
						processors[1].set_parameter(knob, expanderModulatedValues2[knob]);
					}

					if (bIsLightsTurn) {
						ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1)
							.setBrightnessSmooth(0.f, sampleTime);
						ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1 + 1)
							.setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
						ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1 + 2)
							.setBrightnessSmooth(0.f, sampleTime);

						for (knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
							lightParamRed = Ansa::LIGHT_PARAM_1 + knob * 3;
							currentLightGreen = lightParamRed + 1;
							currentLightBlue = lightParamRed + 2;

							ansaExpander->getLight(lightParamRed)
								.setBrightnessSmooth(0.f, sampleTime);
							ansaExpander->getLight(currentLightGreen)
								.setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
							ansaExpander->getLight(currentLightBlue)
								.setBrightnessSmooth(0.f, sampleTime);
						}

						switchExpanderChannel2Lights(true, sampleTime);
					}
					break;
				default:
					break;
				}
			}
		}
#endif

		if (drbOutputBuffer.empty()) {
			while (renderBlock != ioBlock) {
				processChannels(&block[renderBlock], apicesCommon::kBlockSize);
				renderBlock = (renderBlock + 1) % apicesCommon::kBlockCount;
			}

			// TODO: More PLO testing!
			uint32_t gateTriggers = 0;
			gateTriggers |= inputs[INPUT_GATE_1].getVoltage() >= 0.7f ? 1 : 0;
			gateTriggers |= inputs[INPUT_GATE_2].getVoltage() >= 0.7f ? 2 : 0;

			uint32_t buttons = 0;
			buttons |= (params[PARAM_TRIGGER_1].getValue() ? 1 : 0);
			buttons |= (params[PARAM_TRIGGER_2].getValue() ? 2 : 0);

			uint32_t gateInputs = gateTriggers | buttons;

			/* Prepare sample rate conversion.
			   Peaks is sampling at 48kHZ. */
			int inLen = apicesCommon::kBlockSize;
			int outLen = drbOutputBuffer.capacity();
			dsp::Frame<apicesCommon::kChannelCount> frame[apicesCommon::kBlockSize];

			// Process an entire block of data from the IOBuffer.
			for (size_t blockNum = 0; blockNum < apicesCommon::kBlockSize; ++blockNum) {

				Slice slice = NextSlice(1);

				for (size_t channel = 0; channel < apicesCommon::kChannelCount; ++channel) {
					gateFlags[channel] =
						deadman::ExtractGateFlags(gateFlags[channel], gateInputs & (1 << channel));

					frame[blockNum].samples[channel] =
						slice.block->output[channel][slice.frame_index];
				}

				/* A hack to make channel 1 aware of what's going on in channel 2. Used to
				  reset the sequencer. */
				slice.block->input[0][slice.frame_index] = gateFlags[0] | (gateFlags[1] << 4) |
					(buttons & 8 ? deadman::GATE_FLAG_FROM_BUTTON : 0);

				slice.block->input[1][slice.frame_index] =
					gateFlags[1] | (buttons & 2 ? deadman::GATE_FLAG_FROM_BUTTON : 0);
			}

			srcOutput.process(frame, &inLen, drbOutputBuffer.endData(), &outLen);
			drbOutputBuffer.endIncr(outLen);
		}

		// Update outputs.
		if (!drbOutputBuffer.empty()) {
			dsp::Frame<apicesCommon::kChannelCount> frame = drbOutputBuffer.shift();

			// Peaks manual says output spec is 0..8V for envelopes and 10Vpp for audio/CV.
			outputs[OUTPUT_OUT_1].setVoltage(
				rescale(static_cast<float>(frame.samples[0]), 0.f, 65535.f, -8.f, 8.f));
			outputs[OUTPUT_OUT_2].setVoltage(
				rescale(static_cast<float>(frame.samples[1]), 0.f, 65535.f, -8.f, 8.f));
		}
	}

	void changeControlMode() {
		uint16_t parameters[apicesCommon::kKnobCount];
		for (size_t knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
			parameters[knob] = adcValue[knob];
		}

		switch (editMode) {
		case apicesCommon::EDIT_MODE_TWIN:
			processors[0].CopyParameters(&parameters[0], apicesCommon::kKnobCount);
			processors[1].CopyParameters(&parameters[0], apicesCommon::kKnobCount);
			processors[0].set_control_mode(deadman::CONTROL_MODE_FULL);
			processors[1].set_control_mode(deadman::CONTROL_MODE_FULL);
			break;
		case apicesCommon::EDIT_MODE_SPLIT:
			processors[0].CopyParameters(&parameters[0], 2);
			processors[1].CopyParameters(&parameters[2], 2);
			processors[0].set_control_mode(deadman::CONTROL_MODE_HALF);
			processors[1].set_control_mode(deadman::CONTROL_MODE_HALF);
			break;
		default:
			processors[0].set_control_mode(deadman::CONTROL_MODE_FULL);
			processors[1].set_control_mode(deadman::CONTROL_MODE_FULL);
			break;
		}
	}

	void setFunction(uint8_t index, mortuus::ProcessorFunctions f) {
		if (editMode < apicesCommon::EDIT_MODE_FIRST) {
			processorFunctions[0] = processorFunctions[1] = f;
			processors[0].set_function(processorFunctionTable[f][0]);
			processors[1].set_function(processorFunctionTable[f][1]);
		} else {
			processorFunctions[index] = f;
			processors[index].set_function(processorFunctionTable[f][index]);
		}
	}

	void processSwitch(uint16_t switchId) {
		switch (switchId) {
		case apicesCommon::SWITCH_TWIN_MODE:
			if (editMode <= apicesCommon::EDIT_MODE_SPLIT) {
				editMode =
					static_cast<apicesCommon::EditModes>(apicesCommon::EDIT_MODE_SPLIT - editMode);
			}
			changeControlMode();
			saveState();
			break;

		case apicesCommon::SWITCH_EXPERT:
			editMode = static_cast<apicesCommon::EditModes>(
				(editMode + apicesCommon::EDIT_MODE_FIRST) % apicesCommon::EDIT_MODE_LAST);
			processorFunctions[0] = processorFunctions[1];
			processors[0].set_function(processorFunctionTable[processorFunctions[0]][0]);
			processors[1].set_function(processorFunctionTable[processorFunctions[0]][1]);
			lockPots();
			changeControlMode();
			saveState();
			break;

		case apicesCommon::SWITCH_CHANNEL_SELECT:
			if (editMode >= apicesCommon::EDIT_MODE_FIRST) {
				editMode = static_cast<apicesCommon::EditModes>(
					apicesCommon::EDIT_MODE_SECOND - (editMode & 1));

				switch (editMode) {
				case apicesCommon::EDIT_MODE_FIRST:
					params[PARAM_MODE].setValue(processorFunctions[0]);
					break;
				case apicesCommon::EDIT_MODE_SECOND:
					params[PARAM_MODE].setValue(processorFunctions[1]);
					break;
				default:
					break;
				}

				lockPots();
				changeControlMode();
				saveState();
			}
			break;
		}
	}

	void lockPots() {
		std::fill(&adcThreshold[0], &adcThreshold[apicesCommon::kAdcChannelCount],
			apicesCommon::kAdcThresholdLocked);
		std::fill(&snapped[0], &snapped[apicesCommon::kAdcChannelCount], false);
	}

	void pollPots() {
		for (uint8_t knob = 0; knob < apicesCommon::kAdcChannelCount; ++knob) {
			adcLp[knob] =
				(static_cast<int32_t>(params[PARAM_KNOB_1 + knob].getValue()) + adcLp[knob] * 7) >>
				3;
			int32_t value = adcLp[knob];
			int32_t current_value = adcValue[knob];
			if (value >= current_value + adcThreshold[knob] ||
				value <= current_value - adcThreshold[knob] || !adcThreshold[knob]) {
				onPotChanged(knob, value);
				adcValue[knob] = value;
				adcThreshold[knob] = apicesCommon::kAdcThresholdUnlocked;
			}
		}
	}

	void onPotChanged(uint16_t knobId, uint16_t value) {
		switch (editMode) {
		case apicesCommon::EDIT_MODE_TWIN:
			processors[0].set_parameter(knobId, value);
			processors[1].set_parameter(knobId, value);
			potValues[knobId] = value >> 8;
			break;

		case apicesCommon::EDIT_MODE_SPLIT:
			if (knobId < 2) {
				processors[0].set_parameter(knobId, value);
			} else {
				processors[1].set_parameter(knobId - 2, value);
			}
			potValues[knobId] = value >> 8;
			break;

		case apicesCommon::EDIT_MODE_FIRST:
		case apicesCommon::EDIT_MODE_SECOND:
			uint8_t index;
			index = knobId + (editMode - apicesCommon::EDIT_MODE_FIRST) * apicesCommon::kKnobCount;
			deadman::Processors* processor;
			processor = &processors[editMode - apicesCommon::EDIT_MODE_FIRST];

			int16_t delta;
			delta = static_cast<int16_t>(potValues[index]) - static_cast<int16_t>(value >> 8);
			if (delta < 0) {
				delta = -delta;
			}

			if (!bSnapMode || snapped[knobId] || delta <= 2) {
				processor->set_parameter(knobId, value);
				potValues[index] = value >> 8;
				snapped[knobId] = true;
			}
			break;

		case apicesCommon::EDIT_MODE_LAST:
			break;
		}
	}

	void pollSwitches(const ProcessArgs& args, const float& sampleTime) {
		for (uint8_t button = 0; button < apicesCommon::kButtonCount; ++button) {
			if (stSwitches[button].process(params[PARAM_EDIT_MODE + button].getValue())) {
				processSwitch(apicesCommon::SWITCH_TWIN_MODE + button);
			}
		}

		refreshLeds(args, sampleTime);
	}

	void saveState() {
		settings.editMode = editMode;
		settings.processorFunctions[0] = processorFunctions[0];
		settings.processorFunctions[1] = processorFunctions[1];
		std::copy(&potValues[0], &potValues[apicesCommon::kPotCount], &settings.potValues[0]);
		settings.snapMode = bSnapMode;
		displayText1 = mortuus::modeDisplayLabels[settings.processorFunctions[0]];
		displayText2 = mortuus::modeDisplayLabels[settings.processorFunctions[1]];
	}

	void refreshLeds(const ProcessArgs& args, const float& sampleTime) {
		long long systemTimeMs = getSystemTimeMs();

		uint8_t flash = (systemTimeMs >> 7) & 7;
		int currentLight;
		switch (editMode) {
		case apicesCommon::EDIT_MODE_FIRST:
			lights[LIGHT_CHANNEL_1].setBrightnessSmooth(flash == 1, sampleTime);
			lights[LIGHT_CHANNEL_2].setBrightnessSmooth(0.f, sampleTime);
			lights[LIGHT_CHANNEL_SELECT].setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
			lights[LIGHT_CHANNEL_SELECT + 1].setBrightnessSmooth(0.f, sampleTime);
			for (size_t knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
				currentLight = LIGHT_KNOBS_MODE + knob * 3;
				lights[currentLight].setBrightnessSmooth(0.f, sampleTime);
				lights[currentLight + 1].setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
				lights[currentLight + 2].setBrightnessSmooth(0.f, sampleTime);
			}
			break;
		case apicesCommon::EDIT_MODE_SECOND:
			lights[LIGHT_CHANNEL_1].setBrightnessSmooth(0.f, sampleTime);
			lights[LIGHT_CHANNEL_2].setBrightnessSmooth(flash == 1 || flash == 3, sampleTime);
			lights[LIGHT_CHANNEL_SELECT].setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
			lights[LIGHT_CHANNEL_SELECT + 1].setBrightnessSmooth(
				kSanguineButtonLightValue, sampleTime);
			for (size_t knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
				currentLight = LIGHT_KNOBS_MODE + knob * 3;
				lights[currentLight].setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
				lights[currentLight + 1].setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
				lights[currentLight + 2].setBrightnessSmooth(0.f, sampleTime);
			}
			break;
		case apicesCommon::EDIT_MODE_TWIN:
			lights[LIGHT_CHANNEL_1].setBrightnessSmooth(1.f, sampleTime);
			lights[LIGHT_CHANNEL_2].setBrightnessSmooth(1.f, sampleTime);
			lights[LIGHT_CHANNEL_SELECT].setBrightnessSmooth(0.f, sampleTime);
			lights[LIGHT_CHANNEL_SELECT + 1].setBrightnessSmooth(0.f, sampleTime);
			for (size_t knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
				currentLight = LIGHT_KNOBS_MODE + knob * 3;
				lights[currentLight].setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
				lights[currentLight + 1].setBrightnessSmooth(0.f, sampleTime);
				lights[currentLight + 2].setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
			}
			break;
		case apicesCommon::EDIT_MODE_SPLIT:
			lights[LIGHT_CHANNEL_1].setBrightnessSmooth(1.f, sampleTime);
			lights[LIGHT_CHANNEL_2].setBrightnessSmooth(1.f, sampleTime);
			lights[LIGHT_CHANNEL_SELECT].setBrightnessSmooth(0.f, sampleTime);
			lights[LIGHT_CHANNEL_SELECT + 1].setBrightnessSmooth(0.f, sampleTime);
			for (int knob = 0; knob < 2; ++knob) {
				currentLight = LIGHT_KNOBS_MODE + knob * 3;
				lights[currentLight].setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
				lights[currentLight + 1].setBrightnessSmooth(0.f, sampleTime);
				lights[currentLight + 2].setBrightnessSmooth(0.f, sampleTime);
			}
			for (size_t knob = 2; knob < apicesCommon::kKnobCount; ++knob) {
				currentLight = LIGHT_KNOBS_MODE + knob * 3;
				lights[currentLight].setBrightnessSmooth(0.f, sampleTime);
				lights[currentLight + 1].setBrightnessSmooth(0.f, sampleTime);
				lights[currentLight + 2].setBrightnessSmooth(kSanguineButtonLightValue, sampleTime);
			}
			break;
		default:
			break;
		}

		lights[LIGHT_SPLIT_MODE].setBrightnessSmooth(
			(editMode == apicesCommon::EDIT_MODE_SPLIT) * kSanguineButtonLightValue, sampleTime);
		lights[LIGHT_EXPERT_MODE].setBrightnessSmooth(
			(editMode & apicesCommon::EDIT_MODE_FIRST) * kSanguineButtonLightValue, sampleTime);

		mortuus::ProcessorFunctions currentProcessorFunction = getProcessorFunction();
		for (size_t light = 0; light < apicesCommon::kFunctionLightCount; ++light) {
			currentLight = LIGHT_FUNCTION_1 + light;
			switch (mortuus::lightStates[currentProcessorFunction][light]) {
			case LIGHT_ON:
				lights[currentLight].setBrightnessSmooth(1.f, sampleTime);
				break;
			case LIGHT_OFF:
				lights[currentLight].setBrightnessSmooth(0.f, sampleTime);
				break;
			case LIGHT_BLINK:
				lights[currentLight].setBrightnessSmooth(!(systemTimeMs & 256), sampleTime);
				break;
			default:
				break;
			}
		}

		uint16_t buttonsBrightness[apicesCommon::kChannelCount];
		for (uint8_t channel = 0; channel < apicesCommon::kChannelCount; ++channel) {
			switch (processorFunctions[channel]) {
			case mortuus::FUNCTION_DRUM_GENERATOR:
			case mortuus::FUNCTION_FM_DRUM_GENERATOR:
			case mortuus::FUNCTION_RANDOMISED_DRUMS:
			case mortuus::FUNCTION_RANDOM_HI_HAT:
				buttonsBrightness[channel] = abs(lightsBrightness[channel]) >> 8;
				buttonsBrightness[channel] =
					buttonsBrightness[channel] > 255 ? 255 : buttonsBrightness[channel];
				break;
			case mortuus::FUNCTION_LFO:
			case mortuus::FUNCTION_TAP_LFO:
			case mortuus::FUNCTION_FM_LFO:
			case mortuus::FUNCTION_RANDOM_FM_LFO:
			case mortuus::FUNCTION_VARYING_WAVE_LFO:
			case mortuus::FUNCTION_RANDOM_VARYING_WAVE_LFO:
			case mortuus::FUNCTION_PHASE_LOCKED_OSCILLATOR:
			case mortuus::FUNCTION_MINI_SEQUENCER:
			case mortuus::FUNCTION_MOD_SEQUENCER:
				int32_t brightnessVal;
				brightnessVal = static_cast<int32_t>(lightsBrightness[channel]) * 409 >> 8;
				brightnessVal += 32768;
				brightnessVal >>= 8;
				brightnessVal = clamp(brightnessVal, 0, 255);
				buttonsBrightness[channel] = brightnessVal;
				break;
			case mortuus::FUNCTION_TURING_MACHINE:
				buttonsBrightness[channel] = static_cast<uint16_t>(lightsBrightness[channel]) >> 5;
				break;
			default:
				buttonsBrightness[channel] = lightsBrightness[channel] >> 7;
				break;
			}
		}

		bool bIsChannel1Station =
			processors[0].function() == deadman::PROCESSOR_FUNCTION_NUMBER_STATION;
		bool bIsChannel2Station =
			processors[1].function() == deadman::PROCESSOR_FUNCTION_NUMBER_STATION;
		if (bIsChannel1Station || bIsChannel2Station) {
			if (editMode < apicesCommon::EDIT_MODE_FIRST) {
				uint8_t pattern =
					processors[0].number_station().digit() ^ processors[1].number_station().digit();
				for (size_t light = 0; light < apicesCommon::kFunctionLightCount; ++light) {
					lights[LIGHT_FUNCTION_1 + light].setBrightness(pattern & 1);
					pattern = pattern >> 1;
				}
			}
			// Hacky but animates the lights!
			else if (editMode == apicesCommon::EDIT_MODE_FIRST && bIsChannel1Station) {
				int digit = processors[0].number_station().digit();
				for (size_t light = 0; light < apicesCommon::kFunctionLightCount; ++light) {
					lights[LIGHT_FUNCTION_1 + light].setBrightness(light & digit);
				}
			}
			// Ibid.
			else if (editMode == apicesCommon::EDIT_MODE_SECOND && bIsChannel2Station) {
				uint8_t digit = processors[1].number_station().digit();
				for (size_t light = 0; light < apicesCommon::kFunctionLightCount; ++light) {
					lights[LIGHT_FUNCTION_1 + light].setBrightness(light & digit);
				}
			}
			if (bIsChannel1Station) {
				buttonsBrightness[0] = processors[0].number_station().gate() ? 255 : 0;
			}
			if (bIsChannel2Station) {
				buttonsBrightness[1] = processors[1].number_station().gate() ? 255 : 0;
			}
		}

		lights[LIGHT_TRIGGER_1].setBrightnessSmooth(
			rescale(static_cast<float>(buttonsBrightness[0]), 0.f, 255.f, 0.f,
				kSanguineButtonLightValue),
			sampleTime);
		lights[LIGHT_TRIGGER_2].setBrightnessSmooth(
			rescale(static_cast<float>(buttonsBrightness[1]), 0.f, 255.f, 0.f,
				kSanguineButtonLightValue),
			sampleTime);
	}

	void onReset(const ResetEvent& e) override {
		init();
	}

	void onAdd(const AddEvent& e) override {
		jitteredLightsFrequency = kLightsFrequency + (getId() % kLightsFrequency);
		lightsDivider.setDivision(jitteredLightsFrequency);
	}

	void init() {
		std::fill(&potValues[0], &potValues[apicesCommon::kPotCount], 0);
		std::fill(&lightsBrightness[0], &lightsBrightness[apicesCommon::kChannelCount], 0);
		std::fill(&adcLp[0], &adcLp[apicesCommon::kAdcChannelCount], 0);
		std::fill(&adcValue[0], &adcValue[apicesCommon::kAdcChannelCount], 0);
		std::fill(&adcThreshold[0], &adcThreshold[apicesCommon::kAdcChannelCount], 0);
		std::fill(&snapped[0], &snapped[apicesCommon::kAdcChannelCount], false);

		editMode = static_cast<apicesCommon::EditModes>(settings.editMode);
		processorFunctions[0] =
			static_cast<mortuus::ProcessorFunctions>(settings.processorFunctions[0]);
		processorFunctions[1] =
			static_cast<mortuus::ProcessorFunctions>(settings.processorFunctions[1]);
		std::copy(
			&settings.potValues[0], &settings.potValues[apicesCommon::kPotCount], &potValues[0]);

		if (editMode >= apicesCommon::EDIT_MODE_FIRST) {
			lockPots();
			for (uint8_t knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
				processors[0].set_parameter(knob, static_cast<uint16_t>(potValues[knob]) << 8);
				processors[1].set_parameter(
					knob, static_cast<uint16_t>(potValues[knob + apicesCommon::kKnobCount]) << 8);
			}
		}

		bSnapMode = settings.snapMode;

		changeControlMode();
		setFunction(0, processorFunctions[0]);
		setFunction(1, processorFunctions[1]);
	}

	void updateOleds() {
		if (lastEditMode != editMode || lastProcessorFunctions[0] != processorFunctions[0] ||
			lastProcessorFunctions[1] != processorFunctions[1]) {
			if (editMode == apicesCommon::EDIT_MODE_SPLIT) {
				paramQuantities[PARAM_KNOB_1]->name =
					mortuus::knobLabelsSplitMode[processorFunctions[0]].knob1;
				paramQuantities[PARAM_KNOB_2]->name =
					mortuus::knobLabelsSplitMode[processorFunctions[0]].knob2;
				paramQuantities[PARAM_KNOB_3]->name =
					mortuus::knobLabelsSplitMode[processorFunctions[0]].knob3;
				paramQuantities[PARAM_KNOB_4]->name =
					mortuus::knobLabelsSplitMode[processorFunctions[0]].knob4;

#ifndef METAMODULE
				oledText1 = mortuus::displayLabelsSplitMode[processorFunctions[0]].knob1;
				oledText2 = mortuus::displayLabelsSplitMode[processorFunctions[0]].knob2;
				oledText3 = mortuus::displayLabelsSplitMode[processorFunctions[0]].knob3;
				oledText4 = mortuus::displayLabelsSplitMode[processorFunctions[0]].knob4;
#endif

				if (bExpanderConnected) {
					ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_1]->name =
						mortuus::knobLabelsSplitMode[processorFunctions[0]].knob1 +
						apicesCommon::kSuffixCV;
					ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_2]->name =
						mortuus::knobLabelsSplitMode[processorFunctions[0]].knob2 +
						apicesCommon::kSuffixCV;
					ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_3]->name =
						mortuus::knobLabelsSplitMode[processorFunctions[0]].knob3 +
						apicesCommon::kSuffixCV;
					ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_4]->name =
						mortuus::knobLabelsSplitMode[processorFunctions[0]].knob4 +
						apicesCommon::kSuffixCV;

					ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_1]->name =
						mortuus::knobLabelsSplitMode[processorFunctions[0]].knob1;
					ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_2]->name =
						mortuus::knobLabelsSplitMode[processorFunctions[0]].knob2;
					ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_3]->name =
						mortuus::knobLabelsSplitMode[processorFunctions[0]].knob3;
					ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_4]->name =
						mortuus::knobLabelsSplitMode[processorFunctions[0]].knob4;

					ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_1]->name =
						apicesCommon::kLabelInactive;
					ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_2]->name =
						apicesCommon::kLabelInactive;
					ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_3]->name =
						apicesCommon::kLabelInactive;
					ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_4]->name =
						apicesCommon::kLabelInactive;

					ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_1]->name =
						apicesCommon::kLabelInactive;
					ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_2]->name =
						apicesCommon::kLabelInactive;
					ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_3]->name =
						apicesCommon::kLabelInactive;
					ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_4]->name =
						apicesCommon::kLabelInactive;
				}
			} else {
				int currentFunction = -1;
				std::string channelTextDisplay;
				std::string channelTextKnob;
				// Same for both.
				if (editMode == apicesCommon::EDIT_MODE_TWIN) {
					currentFunction = processorFunctions[0];
					channelTextDisplay = "1&2. ";
					channelTextKnob = apicesCommon::kPrefixChannelTwin;

					if (bExpanderConnected) {
						std::string toolTipText;

						toolTipText =
							channelTextKnob + mortuus::knobLabelsTwinMode[currentFunction].knob1;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_1]->name = toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_1]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText =
							channelTextKnob + mortuus::knobLabelsTwinMode[currentFunction].knob2;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_2]->name = toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_2]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText =
							channelTextKnob + mortuus::knobLabelsTwinMode[currentFunction].knob3;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_3]->name = toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_3]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText =
							channelTextKnob + mortuus::knobLabelsTwinMode[currentFunction].knob4;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_4]->name = toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_4]->name =
							toolTipText + apicesCommon::kSuffixCV;

						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_1]->name =
							apicesCommon::kLabelInactive;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_2]->name =
							apicesCommon::kLabelInactive;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_3]->name =
							apicesCommon::kLabelInactive;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_4]->name =
							apicesCommon::kLabelInactive;

						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_1]->name =
							apicesCommon::kLabelInactive;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_2]->name =
							apicesCommon::kLabelInactive;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_3]->name =
							apicesCommon::kLabelInactive;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_4]->name =
							apicesCommon::kLabelInactive;
					}
				}
				// If expert, pick the active set of labels.
				else if (editMode >= apicesCommon::EDIT_MODE_FIRST) {
					int functionOffset = editMode - apicesCommon::EDIT_MODE_FIRST;
					int calculatedChannel = functionOffset + 1;

					currentFunction = processorFunctions[functionOffset];
					channelTextDisplay = string::f("%d. ", calculatedChannel);
					channelTextKnob =
						string::f(apicesCommon::kPrefixChannelExpert, calculatedChannel);

					if (bExpanderConnected) {
						int processor1Function = processorFunctions[0];
						int processor2Function = processorFunctions[1];

						const std::string channel1TextKnob =
							string::f(apicesCommon::kPrefixChannelExpert, 1);
						const std::string channel2TextKnob =
							string::f(apicesCommon::kPrefixChannelExpert, 2);

						std::string toolTipText;

						toolTipText = channel1TextKnob +
							mortuus::knobLabelsTwinMode[processor1Function].knob1;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_1]->name = toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_1]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText = channel1TextKnob +
							mortuus::knobLabelsTwinMode[processor1Function].knob2;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_2]->name = toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_2]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText = channel1TextKnob +
							mortuus::knobLabelsTwinMode[processor1Function].knob3;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_3]->name = toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_3]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText = channel1TextKnob +
							mortuus::knobLabelsTwinMode[processor1Function].knob4;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_4]->name = toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_4]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText = channel2TextKnob +
							mortuus::knobLabelsTwinMode[processor2Function].knob1;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_1]->name =
							toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_1]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText = channel2TextKnob +
							mortuus::knobLabelsTwinMode[processor2Function].knob2;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_2]->name =
							toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_2]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText = channel2TextKnob +
							mortuus::knobLabelsTwinMode[processor2Function].knob3;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_3]->name =
							toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_3]->name =
							toolTipText + apicesCommon::kSuffixCV;

						toolTipText = channel2TextKnob +
							mortuus::knobLabelsTwinMode[processor2Function].knob4;
						ansaExpander->inputInfos[Ansa::INPUT_PARAM_CV_CHANNEL_2_4]->name =
							toolTipText;
						ansaExpander->paramQuantities[Ansa::PARAM_PARAM_CV_CHANNEL_2_4]->name =
							toolTipText + apicesCommon::kSuffixCV;
					}
				}

				paramQuantities[PARAM_KNOB_1]->name =
					channelTextKnob + mortuus::knobLabelsTwinMode[currentFunction].knob1;
				paramQuantities[PARAM_KNOB_2]->name =
					channelTextKnob + mortuus::knobLabelsTwinMode[currentFunction].knob2;
				paramQuantities[PARAM_KNOB_3]->name =
					channelTextKnob + mortuus::knobLabelsTwinMode[currentFunction].knob3;
				paramQuantities[PARAM_KNOB_4]->name =
					channelTextKnob + mortuus::knobLabelsTwinMode[currentFunction].knob4;

#ifndef METAMODULE
				oledText1 =
					channelTextDisplay + mortuus::displayLabelsTwinMode[currentFunction].knob1;
				oledText2 =
					channelTextDisplay + mortuus::displayLabelsTwinMode[currentFunction].knob2;
				oledText3 =
					channelTextDisplay + mortuus::displayLabelsTwinMode[currentFunction].knob3;
				oledText4 =
					channelTextDisplay + mortuus::displayLabelsTwinMode[currentFunction].knob4;
#endif
			}

			lastEditMode = editMode;
			lastProcessorFunctions[0] = processorFunctions[0];
			lastProcessorFunctions[1] = processorFunctions[1];
		}
	}

	void onSampleRateChange(const SampleRateChangeEvent& e) override {
		srcOutput.setRates(apicesCommon::kHardwareRate, static_cast<int>(e.sampleRate));
	}

#ifndef METAMODULE
	void setExpanderChannel1Lights(bool lightIsOn) {
		Light& channel1LightRed = ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1);
		Light& channel1LightGreen = ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1 + 1);
		Light& channel1LightBlue = ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_1 + 2);

		switch (editMode) {
		case apicesCommon::EDIT_MODE_FIRST:
		case apicesCommon::EDIT_MODE_SECOND:
			channel1LightRed.setBrightness(0.f);
			channel1LightGreen.setBrightness((lightIsOn) * (kSanguineButtonLightValue));
			channel1LightBlue.setBrightness(0.f);
			setExpanderChannel2Lights(lightIsOn & true);
			break;
		case apicesCommon::EDIT_MODE_TWIN:
			channel1LightRed.setBrightness((lightIsOn) * (kSanguineButtonLightValue));
			channel1LightGreen.setBrightness(0.f);
			channel1LightBlue.setBrightness((lightIsOn) * (kSanguineButtonLightValue));
			setExpanderChannel2Lights(false);
			break;
		case apicesCommon::EDIT_MODE_SPLIT:
			channel1LightRed.setBrightness((lightIsOn) * (kSanguineButtonLightValue));
			channel1LightGreen.setBrightness(0.f);
			channel1LightBlue.setBrightness(0.f);
			setExpanderChannel2Lights(false);
			break;
		default:
			break;
		}

		for (size_t function = 0; function < apicesCommon::kKnobCount; ++function) {
			Light& currentLightRed = ansaExpander->getLight(Ansa::LIGHT_PARAM_1 + function * 3);
			Light& currentLightGreen =
				ansaExpander->getLight((Ansa::LIGHT_PARAM_1 + function * 3) + 1);
			Light& currentLightBlue =
				ansaExpander->getLight((Ansa::LIGHT_PARAM_1 + function * 3) + 2);

			switch (editMode) {
			case apicesCommon::EDIT_MODE_TWIN:
				currentLightRed.setBrightness((lightIsOn) * (kSanguineButtonLightValue));
				currentLightGreen.setBrightness(0.f);
				currentLightBlue.setBrightness((lightIsOn) * (kSanguineButtonLightValue));
				break;

			case apicesCommon::EDIT_MODE_SPLIT:
				if (function < 2) {
					currentLightRed.setBrightness((lightIsOn) * (kSanguineButtonLightValue));
					currentLightGreen.setBrightness(0.f);
					currentLightBlue.setBrightness(0.f);
				} else {
					currentLightRed.setBrightness(0.f);
					currentLightGreen.setBrightness(0.f);
					currentLightBlue.setBrightness((lightIsOn) * (kSanguineButtonLightValue));
				}
				break;

			case apicesCommon::EDIT_MODE_FIRST:
			case apicesCommon::EDIT_MODE_SECOND:
				currentLightRed.setBrightness(0.f);
				currentLightGreen.setBrightness((lightIsOn) * (kSanguineButtonLightValue));
				currentLightBlue.setBrightness(0.f);
				break;
			default:
				break;
			}
		}
	}

	void setExpanderChannel2Lights(bool lightIsOn) {
		ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_2)
			.setBrightness((lightIsOn) * (kSanguineButtonLightValue));

		for (size_t light = 0; light < apicesCommon::kKnobCount; ++light) {
			ansaExpander->getLight(Ansa::LIGHT_PARAM_CHANNEL_2_1 + light).setBrightness(lightIsOn);
		}
	}

	void switchExpanderChannel2Lights(bool lightIsOn, const float& sampleTime) {
		ansaExpander->getLight(Ansa::LIGHT_SPLIT_CHANNEL_2)
			.setBrightnessSmooth(lightIsOn ? kSanguineButtonLightValue : 0.f, sampleTime);

		for (size_t light = 0; light < apicesCommon::kKnobCount; ++light) {
			ansaExpander->getLight(Ansa::LIGHT_PARAM_CHANNEL_2_1 + light)
				.setBrightnessSmooth(lightIsOn, sampleTime);
		}
	}
#endif

	json_t* dataToJson() override {
		saveState();

		json_t* rootJ = SanguineModule::dataToJson();

		setJsonInt(rootJ, "edit_mode", static_cast<int>(settings.editMode));
		setJsonInt(rootJ, "fcn_channel_1", static_cast<int>(settings.processorFunctions[0]));
		setJsonInt(rootJ, "fcn_channel_2", static_cast<int>(settings.processorFunctions[1]));
		setJsonBoolean(rootJ, "snap_mode", settings.snapMode);

		json_t* potValuesJ = json_array();
		for (int pot : potValues) {
			json_t* potJ = json_integer(pot);
			json_array_append_new(potValuesJ, potJ);
		}
		json_object_set_new(rootJ, "pot_values", potValuesJ);

		if (settings.processorFunctions[0] == mortuus::FUNCTION_TAP_LFO) {
			setJsonInt(rootJ, "tapLFO0", processors[0].getLFOPhaseIncrement());
		}

		if (settings.processorFunctions[1] == mortuus::FUNCTION_TAP_LFO) {
			setJsonInt(rootJ, "tapLFO1", processors[1].getLFOPhaseIncrement());
		}

		if (settings.processorFunctions[0] == mortuus::FUNCTION_PHASE_LOCKED_OSCILLATOR) {
			setJsonInt(rootJ, "tapPLO0", processors[0].getPLOPhaseIncrement());
		}

		if (settings.processorFunctions[1] == mortuus::FUNCTION_PHASE_LOCKED_OSCILLATOR) {
			setJsonInt(rootJ, "tapPLO1", processors[1].getPLOPhaseIncrement());
		}

		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		SanguineModule::dataFromJson(rootJ);

		json_int_t intValue;

		if (getJsonInt(rootJ, "edit_mode", intValue)) {
			settings.editMode = static_cast<apicesCommon::EditModes>(intValue);
		}

		if (getJsonInt(rootJ, "fcn_channel_1", intValue)) {
			settings.processorFunctions[0] = static_cast<mortuus::ProcessorFunctions>(intValue);
		}

		if (getJsonInt(rootJ, "fcn_channel_2", intValue)) {
			settings.processorFunctions[1] = static_cast<mortuus::ProcessorFunctions>(intValue);
		}

		getJsonBoolean(rootJ, "snap_mode", settings.snapMode);

		json_t* potValuesJ = json_object_get(rootJ, "pot_values");
		size_t potValueId;
		json_t* potJ;
		json_array_foreach(potValuesJ, potValueId, potJ) {
			if (potValueId < apicesCommon::kPotCount) {
				settings.potValues[potValueId] = json_integer_value(potJ);
			}
		}

		// Update module internal state from settings.
		init();
		saveState();

		if (settings.processorFunctions[0] == mortuus::FUNCTION_TAP_LFO) {
			if (getJsonInt(rootJ, "tapLFO0", intValue)) {
				processors[0].setLFOPhaseIncrement(intValue);
			}
		}

		if (settings.processorFunctions[1] == mortuus::FUNCTION_TAP_LFO) {
			if (getJsonInt(rootJ, "tapLFO1", intValue)) {
				processors[1].setLFOPhaseIncrement(intValue);
			}
		}

		if (settings.processorFunctions[0] == mortuus::FUNCTION_PHASE_LOCKED_OSCILLATOR) {
			if (getJsonInt(rootJ, "tapPLO0", intValue)) {
				processors[0].setPLOPhaseIncrement(intValue);
			}
		}

		if (settings.processorFunctions[1] == mortuus::FUNCTION_PHASE_LOCKED_OSCILLATOR) {
			if (getJsonInt(rootJ, "tapPLO1", intValue)) {
				processors[1].setPLOPhaseIncrement(intValue);
			}
		}
	}

	inline Slice NextSlice(size_t size) {
		Slice s;
		s.block = &block[ioBlock];
		s.frame_index = ioFrame;
		ioFrame += size;
		if (ioFrame >= apicesCommon::kBlockSize) {
			ioFrame -= apicesCommon::kBlockSize;
			ioBlock = (ioBlock + 1) % apicesCommon::kBlockCount;
		}
		return s;
	}

	inline mortuus::ProcessorFunctions getProcessorFunction() const {
		return editMode == apicesCommon::EDIT_MODE_SECOND ? processorFunctions[1]
														  : processorFunctions[0];
	}

	inline void setLedBrightness(int channel, int16_t value) {
		lightsBrightness[channel] = value;
	}

	inline void processChannels(Block* inBlock, size_t size) {
		for (size_t channel = 0; channel < apicesCommon::kChannelCount; ++channel) {
			processors[channel].Process(inBlock->input[channel], output, size);
			setLedBrightness(channel, output[0]);
			for (size_t blockNum = 0; blockNum < size; ++blockNum) {
				// From calibration_data.h, shifting signed to unsigned values.
				int32_t shiftedValue = 32767 + static_cast<int32_t>(output[blockNum]);
				shiftedValue = clamp(shiftedValue, 0, 65535);
				inBlock->output[channel][blockNum] = static_cast<uint16_t>(shiftedValue);
			}
		}
	}

#ifndef METAMODULE
	void onBypass(const BypassEvent& e) override {
		if (bExpanderConnected) {
			ansaExpander->getLight(Ansa::LIGHT_MASTER_MODULE).setBrightness(0.f);
			setExpanderChannel1Lights(false);
		}
		Module::onBypass(e);
	}

	void onUnBypass(const UnBypassEvent& e) override {
		if (bExpanderConnected) {
			ansaExpander->getLight(Ansa::LIGHT_MASTER_MODULE)
				.setBrightness(kSanguineButtonLightValue);
			setExpanderChannel1Lights(true);
		}
		Module::onUnBypass(e);
	}

	void onExpanderChange(const ExpanderChangeEvent& e) override {
		if (e.side == 1) {
			Module* rightModule = getRightExpander().module;
			bExpanderConnected =
				(rightModule && rightModule->getModel() == modelAnsa && !rightModule->isBypassed());

			if (bExpanderConnected) {
				ansaExpander = dynamic_cast<Ansa*>(rightModule);
			}

			if (bHadExpander && (bHadExpander != bExpanderConnected)) {
				for (size_t knob = 0; knob < apicesCommon::kKnobCount; ++knob) {
					switch (editMode) {
					case apicesCommon::EDIT_MODE_TWIN:
						processors[0].set_parameter(knob, potValues[knob] << 8);
						processors[1].set_parameter(knob, potValues[knob] << 8);
						break;

					case apicesCommon::EDIT_MODE_SPLIT:
						if (knob < 2) {
							processors[0].set_parameter(knob, potValues[knob] << 8);
						} else {
							processors[1].set_parameter(knob, potValues[knob - 2] << 8);
						}
						break;

					case apicesCommon::EDIT_MODE_FIRST:
					case apicesCommon::EDIT_MODE_SECOND:
						processors[0].set_parameter(knob, potValues[knob] << 8);
						processors[1].set_parameter(
							knob, potValues[knob + apicesCommon::kChannel2Offset] << 8);
						break;
					default:
						break;
					}
				}
				bHadExpander = false;
			}
		}
		Module::onExpanderChange(e);
	}
#endif
};

struct MortuusWidget : SanguineModuleWidget {
	explicit MortuusWidget(Mortuus* module) {
		setModule(module);

		moduleName = "mortuus";
		panelSize = sanguineThemes::SIZE_22;
		backplateColor = sanguineThemes::PLATE_RED;

		makePanel();

		addScrews(SCREW_ALL);

		FramebufferWidget* mortuusFramebuffer = new FramebufferWidget();
		addChild(mortuusFramebuffer);

#ifndef METAMODULE
		addChild(createLightCentered<SmallLight<OrangeLight>>(
			millimetersToPixelsVec(109.052, 5.573), module, Mortuus::LIGHT_EXPANDER));
#endif

		SanguineMatrixDisplay* displayChannel1 =
			new SanguineMatrixDisplay(12, module, 52.833, 27.965);
		mortuusFramebuffer->addChild(displayChannel1);
		displayChannel1->fallbackString = mortuus::modeDisplayLabels[0];

		SanguineMatrixDisplay* displayChannel2 =
			new SanguineMatrixDisplay(12, module, 52.833, 40.557);
		mortuusFramebuffer->addChild(displayChannel2);
		displayChannel2->fallbackString = mortuus::modeDisplayLabels[0];

		addParam(createParamCentered<Rogan2SGray>(
			millimetersToPixelsVec(99.527, 34.261), module, Mortuus::PARAM_MODE));

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<RedLight>>>(
			millimetersToPixelsVec(56.011, 79.582), module, Mortuus::PARAM_EDIT_MODE,
			Mortuus::LIGHT_SPLIT_MODE));
		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<BlueLight>>>(
			millimetersToPixelsVec(10.375, 50.212), module, Mortuus::PARAM_EXPERT_MODE,
			Mortuus::LIGHT_EXPERT_MODE));
		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<GreenRedLight>>>(
			millimetersToPixelsVec(10.375, 34.272), module, Mortuus::PARAM_CHANNEL_SELECT,
			Mortuus::LIGHT_CHANNEL_SELECT));

		addParam(createParamCentered<CKD6>(
			millimetersToPixelsVec(10.375, 69.669), module, Mortuus::PARAM_TRIGGER_1));
		addParam(createParamCentered<CKD6>(
			millimetersToPixelsVec(10.375, 115.9), module, Mortuus::PARAM_TRIGGER_2));

		addChild(createLightCentered<CKD6Light<RedLight>>(
			millimetersToPixelsVec(10.375, 69.669), module, Mortuus::LIGHT_TRIGGER_1));
		addChild(createLightCentered<CKD6Light<BlueLight>>(
			millimetersToPixelsVec(10.375, 115.9), module, Mortuus::LIGHT_TRIGGER_2));

		addChild(createLightCentered<SmallLight<OrangeLight>>(
			millimetersToPixelsVec(91.652, 25.986), module, Mortuus::LIGHT_FUNCTION_1));
		addChild(createLightCentered<SmallLight<OrangeLight>>(
			millimetersToPixelsVec(107.402, 25.986), module, Mortuus::LIGHT_FUNCTION_2));
		addChild(createLightCentered<SmallLight<OrangeLight>>(
			millimetersToPixelsVec(91.652, 42.136), module, Mortuus::LIGHT_FUNCTION_3));
		addChild(createLightCentered<SmallLight<OrangeLight>>(
			millimetersToPixelsVec(107.402, 42.136), module, Mortuus::LIGHT_FUNCTION_4));

		addChild(createLightCentered<MediumLight<RedLight>>(
			millimetersToPixelsVec(16.113, 27.965), module, Mortuus::LIGHT_CHANNEL_1));
		addChild(createLightCentered<MediumLight<RedLight>>(
			millimetersToPixelsVec(16.113, 40.557), module, Mortuus::LIGHT_CHANNEL_2));

		addParam(createParamCentered<Sanguine2PSRed>(
			millimetersToPixelsVec(30.264, 62.728), module, Mortuus::PARAM_KNOB_1));
		addParam(createParamCentered<Sanguine2PSRed>(
			millimetersToPixelsVec(81.759, 62.728), module, Mortuus::PARAM_KNOB_2));
		addParam(createParamCentered<Sanguine2PSBlue>(
			millimetersToPixelsVec(30.264, 96.558), module, Mortuus::PARAM_KNOB_3));
		addParam(createParamCentered<Sanguine2PSBlue>(
			millimetersToPixelsVec(81.759, 96.558), module, Mortuus::PARAM_KNOB_4));

		addChild(createLightCentered<MediumLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(41.987, 62.728), module, Mortuus::LIGHT_KNOBS_MODE));
		addChild(createLightCentered<MediumLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(69.978, 62.728), module, Mortuus::LIGHT_KNOBS_MODE + 1 * 3));
		addChild(createLightCentered<MediumLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(41.987, 96.558), module, Mortuus::LIGHT_KNOBS_MODE + 2 * 3));
		addChild(createLightCentered<MediumLight<RedGreenBlueLight>>(
			millimetersToPixelsVec(69.978, 96.558), module, Mortuus::LIGHT_KNOBS_MODE + 3 * 3));

		addInput(createInputCentered<BananutGreen>(
			millimetersToPixelsVec(10.375, 84.976), module, Mortuus::INPUT_GATE_1));
		addInput(createInputCentered<BananutGreen>(
			millimetersToPixelsVec(10.375, 100.593), module, Mortuus::INPUT_GATE_2));

		addOutput(createOutputCentered<BananutRed>(
			millimetersToPixelsVec(101.388, 100.846), module, Mortuus::OUTPUT_OUT_1));
		addOutput(createOutputCentered<BananutRed>(
			millimetersToPixelsVec(101.388, 116.989), module, Mortuus::OUTPUT_OUT_2));

#ifndef METAMODULE
		Sanguine96x32OLEDDisplay* oledDisplay1 =
			new Sanguine96x32OLEDDisplay(module, 30.264, 74.91);
		mortuusFramebuffer->addChild(oledDisplay1);
		oledDisplay1->fallbackString = mortuus::displayLabelsTwinMode[0].knob1;

		Sanguine96x32OLEDDisplay* oledDisplay2 =
			new Sanguine96x32OLEDDisplay(module, 81.759, 74.91);
		mortuusFramebuffer->addChild(oledDisplay2);
		oledDisplay2->fallbackString = mortuus::displayLabelsTwinMode[0].knob2;

		Sanguine96x32OLEDDisplay* oledDisplay3 =
			new Sanguine96x32OLEDDisplay(module, 30.264, 84.057);
		mortuusFramebuffer->addChild(oledDisplay3);
		oledDisplay3->fallbackString = mortuus::displayLabelsTwinMode[0].knob3;

		Sanguine96x32OLEDDisplay* oledDisplay4 =
			new Sanguine96x32OLEDDisplay(module, 81.759, 84.057);
		mortuusFramebuffer->addChild(oledDisplay4);
		oledDisplay4->fallbackString = mortuus::displayLabelsTwinMode[0].knob4;

		SanguineBloodLogoLight* bloodLogo = new SanguineBloodLogoLight(module, 46.116, 110.175);
		addChild(bloodLogo);

		SanguineMutantsLogoLight* mutantsLogo =
			new SanguineMutantsLogoLight(module, 59.118, 117.108);
		addChild(mutantsLogo);
#endif

		if (module) {
#ifdef METAMODULE
			module->displayText1 = mortuus::modeDisplayLabels[0];
			module->displayText2 = mortuus::modeDisplayLabels[0];
#endif
			displayChannel1->values.displayText = &module->displayText1;
			displayChannel2->values.displayText = &module->displayText2;

#ifndef METAMODULE
			oledDisplay1->oledText = &module->oledText1;
			oledDisplay2->oledText = &module->oledText2;
			oledDisplay3->oledText = &module->oledText3;
			oledDisplay4->oledText = &module->oledText4;
#endif
		}
	}

	void appendContextMenu(Menu* menu) override {
		SanguineModuleWidget::appendContextMenu(menu);

		menu->addChild(new MenuSeparator);
		Mortuus* mortuus = dynamic_cast<Mortuus*>(this->module);

		menu->addChild(createBoolPtrMenuItem("Knob pickup (snap)", "", &mortuus->bSnapMode));

#ifndef METAMODULE
		menu->addChild(new MenuSeparator());
		if (mortuus->bExpanderConnected) {
			menu->addChild(createMenuLabel("Ansa expander already connected"));
		} else {
			menu->addChild(createMenuItem(
				"Add Ansa expander", "", [=]() { mortuus->addExpander(modelAnsa, this); }));
		}
#endif
	}
};

Model* modelMortuus = createModel<Mortuus, MortuusWidget>("Sanguine-Mortuus");