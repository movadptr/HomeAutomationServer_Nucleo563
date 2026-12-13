/*
 * node.c
 *
 *  Created on: Jul 15, 2025
 *      Author: asdman
 */

///includes///////////////////////////////////////////////////

#include "master_node.h"
#include "LM71_SPI_temp_sensor.h"
#include "tx_api.h"

///variables//////////////////////////////////////////////////

volatile uint16_t** node_capabilities_pp = NULL;
volatile uint32_t** node_data_pp = NULL;

extern volatile uint8_t uart_state;
extern volatile uint16_t uart_rx_buff[N_MAX_RX_BUFF];
extern volatile uint16_t uart_rx_buff_indx;

TX_MUTEX uart2_mutex;

///functions//////////////////////////////////////////////////

/*
 * desc: writes to the node in the given address
 */
int8_t N_MasterWriteNodeData(uint8_t nodeaddr, uint8_t function, uint32_t data)
{
	tx_mutex_get(&uart2_mutex, TX_WAIT_FOREVER);

	if((nodeaddr == 0) || (nodeaddr > N_NODE_AMOUNT))//bad addr
	{
		return -1;
	}

	uint16_t txdata[10] = {N_ADDR|nodeaddr, 10, N_CMD_WRITE_NACK, function, (uint16_t)((data>>0)&0xff), (uint16_t)((data>>8)&0xff), (uint16_t)((data>>16)&0xff), (uint16_t)((data>>24)&0xff), 0x0000, N_IDLE_CHAR};
	N_UART_Transmit(txdata, 10);

	//todo receive with ack cmd
	tx_mutex_put(&uart2_mutex);

	return 0;
}

/*
 * desc: Reads from the first node in the given address
 */
int8_t N_MasterReadNodeData(uint8_t nodeaddr, uint8_t function, volatile uint32_t* data)
{
	tx_mutex_get(&uart2_mutex, TX_WAIT_FOREVER);

	if((nodeaddr == 0) || (nodeaddr > N_NODE_AMOUNT))//bad addr
	{
		return -1;
	}

	uint16_t txdata[6] = {N_ADDR|nodeaddr, 6, N_CMD_READ, function, 0x0000, N_IDLE_CHAR};
	uint16_t rxdata[N_MAX_RX_BUFF];
	uint8_t rxlen = 0;

	if(N_UART_transmit_receive_r(txdata, 6, rxdata, &rxlen)==0)
	{
		if(data != NULL)
		{
			*data = ((rxdata[4]<<0) | (rxdata[5]<<8) | (rxdata[6]<<16) | (rxdata[7]<<24));//save received data
		}
	}


	tx_mutex_put(&uart2_mutex);

	return 0;
}

/*
 * desc: Writes to the first node in the node list which has the given function
 */
void N_WriteEveryRelevantNode(uint8_t function, uint32_t data, volatile uint16_t*** capabilities_ppp, volatile uint32_t*** node_data_ppp)
{
	tx_mutex_get(&uart2_mutex, TX_WAIT_FOREVER);

	TX_THREAD *thread_ptr;;
	UINT priority;
	UINT new_priority = 0;

	thread_ptr = tx_thread_identify();
	if(thread_ptr != NULL)
	{
		priority = thread_ptr -> tx_thread_user_priority;
		//temporarily elevating the thread priority to max, so when the thread wakes from sleep the scheduler surely won't change to another, thus the time critical communication won't be bothered
		tx_thread_priority_change(thread_ptr, new_priority, &priority);

		uint16_t txdata[10] = {N_ADDR, 10, N_CMD_WRITE_NACK, function, (uint16_t)((data>>0)&0xff), (uint16_t)((data>>8)&0xff), (uint16_t)((data>>16)&0xff), (uint16_t)((data>>24)&0xff), 0x0000, N_IDLE_CHAR};
		for(uint8_t nodeindx=0; nodeindx<N_NODE_AMOUNT; nodeindx++)
		{
			for(uint8_t cindx=0; (*capabilities_ppp)[nodeindx][cindx]!=0; cindx++)
			{
				if((*capabilities_ppp)[nodeindx][cindx] == function)
				{
					txdata[0] = (N_ADDR|(nodeindx+1));
					tx_thread_sleep(1);//1ms
					N_UART_Transmit(txdata, 10);
					//todo receive with ack cmd
					(*node_data_ppp)[nodeindx][cindx] = data;//also store it locally
				}else{}
			}
		}
		//restore priority
		tx_thread_priority_change(thread_ptr, priority, &new_priority);
	}
	else{ Error_Handler();}




	tx_mutex_put(&uart2_mutex);
}

/*
 * desc: Reads from the first node in the node list which has the given function
 */
void N_MasterReadFirstRelevantNodeData(uint8_t function, volatile uint32_t** data, volatile uint16_t*** capabilities_ppp, volatile uint32_t*** node_data_ppp)
{
	tx_mutex_get(&uart2_mutex, TX_WAIT_FOREVER);

	TX_THREAD *thread_ptr;;
	UINT priority;
	UINT new_priority = 0;

	thread_ptr = tx_thread_identify();
	if(thread_ptr != NULL)
	{
		priority = thread_ptr -> tx_thread_user_priority;
		//temporarily elevating the thread priority to max, so when the thread wakes from sleep the scheduler surely won't change to another, thus the time critical communication won't be bothered
		tx_thread_priority_change(thread_ptr, new_priority, &priority);

		uint16_t txdata[6] = {N_ADDR, 6, N_CMD_READ, function, 0x0000, N_IDLE_CHAR};
		uint16_t rxdata[N_MAX_RX_BUFF];
		uint8_t rxlen = 0;

		for(uint8_t nodeindx=0; nodeindx<N_NODE_AMOUNT; nodeindx++)
		{
			for(uint8_t cindx=0; (*capabilities_ppp)[nodeindx][cindx]!=0; cindx++)
			{
				if((*capabilities_ppp)[nodeindx][cindx] == function)
				{
					txdata[0] = (N_ADDR|(nodeindx+1));
					tx_thread_sleep(1);//1ms
					if(N_UART_transmit_receive_r(txdata, 6, rxdata, &rxlen)==0)
					{
						(*node_data_ppp)[nodeindx][cindx] = ((rxdata[4]<<0) | (rxdata[5]<<8) | (rxdata[6]<<16) | (rxdata[7]<<24));//save received data
						if(data!=NULL)
						{
							*data = &((*node_data_ppp)[nodeindx][cindx]);//copy received data location to use immediately
						}
						else
						{
							*data = NULL;
						}
					}
					return;
				}
			}
		}
		//restore priority
		tx_thread_priority_change(thread_ptr, priority, &new_priority);
	}
	else{ Error_Handler();}

	tx_mutex_put(&uart2_mutex);
}

/*
 * desc: read all data from every node
 */
void N_MasterRefreshAllNodeData(volatile uint16_t*** capabilities_ppp, volatile uint32_t*** node_data_ppp)
{
	tx_mutex_get(&uart2_mutex, TX_WAIT_FOREVER);

	TX_THREAD *thread_ptr;;
	UINT priority;
	UINT new_priority = 0;

	thread_ptr = tx_thread_identify();
	if(thread_ptr != NULL)
	{
		priority = thread_ptr -> tx_thread_user_priority;
		//temporarily elevating the thread priority to max, so when the thread wakes from sleep the scheduler surely won't change to another, thus the time critical communication won't be bothered
		tx_thread_priority_change(thread_ptr, new_priority, &priority);

		uint16_t txdata[6] = {N_ADDR, 6, N_CMD_READ, 0x0000, 0x0000, N_IDLE_CHAR};
		uint16_t rxdata[N_MAX_RX_BUFF];
		uint8_t rxlen = 0;

		for(uint8_t nodeindx=0; nodeindx<N_NODE_AMOUNT; nodeindx++)
		{
			for(uint8_t cindx=0; (*capabilities_ppp)[nodeindx][cindx]!=0; cindx++)
			{
				txdata[0] = (N_ADDR|(nodeindx+1));
				txdata[3] = (*capabilities_ppp)[nodeindx][cindx];
				if(N_UART_transmit_receive_r(txdata, 6, rxdata, &rxlen)==0)
				{
					(*node_data_ppp)[nodeindx][cindx] = ((rxdata[4]<<0) | (rxdata[5]<<8) | (rxdata[6]<<16) | (rxdata[7]<<24));
				}
				tx_thread_sleep(4);//4ms  //TODO debug, why is it working with this?????
			}
		}
		//restore priority
		tx_thread_priority_change(thread_ptr, priority, &new_priority);
	}
	else{ Error_Handler();}

	tx_mutex_put(&uart2_mutex);
}

uint8_t N_MasterInitNodeNetwork(volatile uint16_t*** capabilitiesf_ppp, volatile uint32_t*** node_data_ppp)
{
	//no mutex, called before rtos init

	uint16_t addr = 0;

	uint16_t txdata[5] = {N_ADDR, 5, N_CMD_GET_CAPABILITIES, 0x0000/*dummy tmp CRC val*/, N_IDLE_CHAR};
	uint16_t rxdata[N_MAX_RX_BUFF];
	uint8_t rxlen = 0;
	uint8_t err = 0;

	//allocate mem for capabilities
	*capabilitiesf_ppp = (volatile uint16_t**)calloc(N_NODE_AMOUNT, sizeof(volatile uint16_t*));
	if(*capabilitiesf_ppp == NULL)	{ Error_Handler();}
	//allocate mem for data
	*node_data_ppp = (volatile uint32_t**)calloc(N_NODE_AMOUNT, sizeof(volatile uint32_t*));
	if(*node_data_ppp == NULL)	{ Error_Handler();}


	while(addr < N_NODE_AMOUNT)
	{
		txdata[0] = (N_ADDR|(addr+1));
		HAL_Delay(1);
		if(N_UART_transmit_receive_r(txdata, 5, rxdata, &rxlen)==0)
		{
			N_MasterStoreCapabilities(rxdata, rxlen, capabilitiesf_ppp, addr, node_data_ppp);
		}
		else
		{
			err++;
		}
		addr++;
	}
	return err;
}

int8_t N_UART_transmit_receive_r(uint16_t* txdata, uint8_t txlen, uint16_t* rxdata, uint8_t* rxlen)
{
	int8_t retries = 2;
	int8_t rxret = 0;

	N_UART_Transmit(txdata, txlen);
	do
	{
		rxret = N_UART_receive(rxdata, rxlen);

#if ENABLE_ERROR_MSGS_ON_UART
		if(rxret == -1)
		{
			printf("#ERROR receive timeout at node%i for tx msg:",txdata[0]&(~N_ADDR));//mask out the 0x100 address marker
			for(uint16_t indx = 1; indx<txdata[1]; indx++)//use the DLC field as a limit for the loop
			{
				printf("%04x ",txdata[indx]);
			}
			printf("\r\n");
		}
#endif
		retries--;
	}
	while((rxret!=0) && (retries>=0));

	return rxret;
}

int8_t N_UART_receive(uint16_t* rxdata, uint8_t* len)
{
	uint32_t cnt = 0;
	LL_GPIO_ResetOutputPin(RS485_DIR_GPIO_Port, RS485_DIR_Pin);//set RS485 transceiver to rx mode //bab

	while((uart_state != UART_WAIT_FOR_PROCESS) && (cnt<10000000)) //probably about 37ms //TODO make a proper timeout
	{
		__NOP();
		cnt++;
	}

	if(cnt >= 10000000)//timeout elapsed without receiveing the whole msg
	{
		uart_rx_buff[1] = 10;
		uart_rx_buff[2] = N_CMD_READ;
		uart_rx_buff[3] = N_FUNCTION_NONE;
		uart_rx_buff[4] = 0;
		uart_rx_buff[5] = 0;
		uart_rx_buff[6] = 0;
		uart_rx_buff[7] = 0;
		uart_rx_buff[8] = 0;
		uart_rx_buff[9] = 0x1ff;
		uart_rx_buff_indx=10;
		HAL_GPIO_TogglePin(RED_LED_GPIO_Port, RED_LED_Pin);
		return -1;
	}

	if(len != NULL)
	{
		(*len) = uart_rx_buff_indx;
	}

	memcpy((void*)rxdata, (void*)uart_rx_buff, (*len)*2/*bc the size is 16 bit, and this copies bytes*/);

	uart_state = UART_READY;

	return 0;
}

/*
 * txbuff -
 * len - length of buffer (num of uint16_t elements)
 */
void N_UART_Transmit(uint16_t* txdata, uint8_t len)
{
	uint8_t indx = 0;

	uart_state = UART_TRANSMITTING;
	LL_GPIO_SetOutputPin(RS485_DIR_GPIO_Port, RS485_DIR_Pin);//set RS485 transceiver to tx mode
	while(indx<len)
	{
		LL_USART_TransmitData9(USART2, txdata[indx]);
		indx ++;
		while(LL_USART_IsActiveFlag_TC(USART2) == 0)
		{
			__NOP();
		}
	}
	LL_GPIO_ResetOutputPin(RS485_DIR_GPIO_Port, RS485_DIR_Pin);//set RS485 transceiver to rx mode

	uart_state = UART_READY;
}

void N_MasterStoreCapabilities(volatile uint16_t* rxbuff, uint8_t rxlen, volatile uint16_t*** capabilitiesf_ppp, uint8_t addr, volatile uint32_t*** node_data_ppp)
{
	//ADDR DLC CMD DATA1 DATA2 ... DATAN CRC IDLE
	//0    1   2   3     4     ...
	uint8_t clen = 0;

	if(rxlen > 5)
	{
		clen = (rxlen-5);//ADDR+DLC+CMD+CRC+IDLE
	}
	else
	{
		Error_Handler();
	}

	//allocate mem for this node capabilities
	(*capabilitiesf_ppp)[addr] = (uint16_t*)calloc(clen+1, sizeof(uint16_t));//+1 to have a fix zero byte at the end //calloc ensures termination zero is there
	if((*capabilitiesf_ppp)[addr] == NULL)	{ Error_Handler();}
	//allocate mem for this node data
	(*node_data_ppp)[addr] = (uint32_t*)calloc(clen, sizeof(uint32_t));
	if((*node_data_ppp)[addr] == NULL)	{ Error_Handler();}

	//copy capabilities to allocated mem
	uint8_t rxindx = 3;
	uint8_t capindx = 0;
	while(capindx <= clen)// "<=" to incorporate terminating 0
	{
		(*capabilitiesf_ppp)[addr][capindx] = rxbuff[rxindx];
		capindx++;
		rxindx++;
	}
}


/*
 * desc: Gets the first node data in the local variable structure which has the given function
 */
void N_MasterGetFirstRelevantNodeData(uint8_t function, volatile uint32_t* data, volatile uint16_t*** capabilities_ppp, volatile uint32_t*** node_data_ppp)
{
	for(uint8_t nodeindx=0; nodeindx<N_NODE_AMOUNT; nodeindx++)
	{
		for(uint8_t cindx=0; (*capabilities_ppp)[nodeindx][cindx]!=0; cindx++)
		{
			if((*capabilities_ppp)[nodeindx][cindx] == function)
			{
				if(data!=NULL)
				{
					*data = (*node_data_ppp)[nodeindx][cindx];
				}
				return;
			}
		}
	}
}

/*
 * desc: read local stored data
 * nd - data block for node
 * data - pointer to variable where to store the value
 * function - what kind of data to get (values are in node.h at section: node functions)
 * capabilitiesf - block which stores what node functions are available in the current node
 */
int8_t N_GetNodeData(volatile uint32_t* nd, uint32_t* data, uint8_t function, volatile uint16_t* capabilitiesf)
{
	uint8_t i = 0;
	while(capabilitiesf[i])
	{
		if(capabilitiesf[i] == function)
		{
			*data = nd[i];
			return 0;
		}
		i++;
	}
	return -1;
}

/*
 * desc: overwrite local stored data
 * nd - data block for node
 * data - data to store
 * function - what kind of data to store (values are in node.h at section: node functions)
 * capabilitiesf - block which stores what node functions are vailable in the current node
 * datachangef - variable to notify caller where the data was stored
 */
int8_t N_StoreNodeData(volatile uint32_t* nd, uint32_t data, uint8_t function, volatile uint16_t* capabilitiesf, volatile uint8_t* datachangef)
{
	uint8_t i = 0;
	while(capabilitiesf[i])
	{
		if(capabilitiesf[i] == function)
		{
			if(nd[i] != data)
						  
			{
				nd[i] = data;
				if(datachangef != NULL)
				{
					*datachangef |= (1<<i);
				}
			}

			return 0;
		}
		i++;
	}
	return -1;
}
