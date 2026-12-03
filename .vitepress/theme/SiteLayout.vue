<script setup>
import DefaultTheme from "vitepress/theme-without-fonts";

const { Layout } = DefaultTheme;
const switchRows = [
  ["1", "2", "3", "4", "⌃"],
  ["A", "B", "C", "D", "⌄"],
];
const litSwitches = new Set(["1", "⌄"]);
</script>

<template>
  <Layout>
    <template #home-hero-image>
      <div class="captain-face" aria-hidden="true">
        <div class="captain-face-mark">OPEN<br />CAPTAIN</div>
        <div class="captain-face-display">
          <span>STAGE</span>
          <strong>01</strong>
          <b>CLEAN</b>
          <span>CC 80 · CH 15</span>
        </div>
        <div class="captain-face-knob"></div>
        <div class="captain-face-slot"></div>
        <div v-for="(row, index) in switchRows" :key="index" class="captain-face-row">
          <div v-for="key in row" :key="key" class="captain-face-switch" :class="{ 'is-lit': litSwitches.has(key) }">
            <span class="captain-face-ring"></span>
            <span class="captain-face-label">{{ key }}</span>
          </div>
        </div>
      </div>
    </template>
  </Layout>
</template>
